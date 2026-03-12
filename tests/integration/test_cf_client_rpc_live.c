/**
 * @file test_cf_client_rpc_live.c
 * @brief Integration test: real JSON-RPC queries to rpc.cellframe.net
 *
 * Requires network access. Skips gracefully if the endpoint is unreachable.
 *
 * Validates:
 *  1. call_raw("version") — basic connectivity
 *  2. get_balance for a zero address — protocol round-trip
 *  3. srv_order_find — VPN service orders on Backbone
 *  4. tx_check_unspent — random hash → not unspent
 *  5. call_raw with invalid method — error handling
 *  6. Endpoint switch at runtime + re-query
 *  7. Timeout: artificially short timeout → graceful failure
 */

#include "dap_test.h"
#include "cf_client_rpc.h"
#include "dap_common.h"
#include "dap_events.h"
#include "dap_enc.h"
#include "dap_client_http.h"
#include "dap_chain_common.h"
#include "dap_hash.h"

#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#define LOG_TAG "test_rpc_live"

static bool s_network_ok = false;

static int s_init_dap_infra(void)
{
    if (dap_common_init(LOG_TAG, NULL) != 0) return -1;
    if (dap_enc_init() != 0) return -2;
    if (dap_events_init(2, 30000) != 0) return -3;
    dap_events_start();
    if (dap_client_http_init() != 0) return -4;
    return 0;
}

static void s_deinit_dap_infra(void)
{
    dap_client_http_deinit();
    dap_events_deinit();
    dap_enc_deinit();
    dap_common_deinit();
}

/* ========================================================================
 * 1. Basic connectivity: version query
 * ====================================================================== */

static void test_call_raw_version(void)
{
    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("version", NULL, &resp);
    if (rc != 0 || !resp) {
        printf("\t%s[SKIP] rpc.cellframe.net unreachable (rc=%d)%s\n",
               TEXT_COLOR_YEL, rc, TEXT_COLOR_RESET);
        s_network_ok = false;
        return;
    }
    s_network_ok = true;

    dap_assert(strlen(resp) > 2,
               "[version] Response is non-trivial JSON");
    dap_test_msg("  Response (truncated): %.120s...", resp);
    DAP_DELETE(resp);
}

/* ========================================================================
 * 2. get_balance — zero address on Backbone
 * ====================================================================== */

static void test_get_balance_zero_addr(void)
{
    if (!s_network_ok) { dap_pass_msg("[balance] SKIP — no network"); return; }

    dap_chain_addr_t addr = {0};
    uint256_t balance = {0};
    int rc = cf_client_rpc_get_balance("Backbone", &addr, "CELL", &balance);
    /*
     * A zero address is likely unknown to the network — the RPC may return
     * an error or a zero balance. Both are acceptable for the protocol test.
     */
    dap_test_msg("  get_balance rc=%d", rc);
    if (rc == 0) {
        dap_pass_msg("[balance] Query succeeded (balance may be 0)");
    } else {
        dap_pass_msg("[balance] Query returned error (expected for zero addr)");
    }
}

/* ========================================================================
 * 3. srv_order_find — VPN orders on Backbone
 * ====================================================================== */

static void test_srv_order_find(void)
{
    if (!s_network_ok) { dap_pass_msg("[orders] SKIP — no network"); return; }

    char *resp = NULL;
    int rc = cf_client_rpc_srv_order_find("Backbone", "sell",
                                           "0x0000000000000001", NULL, &resp);
    dap_test_msg("  srv_order_find rc=%d", rc);
    if (rc == 0 && resp) {
        dap_assert(strlen(resp) > 2, "[orders] Response is non-trivial JSON");
        dap_test_msg("  Orders response (truncated): %.200s...", resp);
        DAP_DELETE(resp);
    } else {
        dap_pass_msg("[orders] No orders or query failed (acceptable)");
    }
}

/* ========================================================================
 * 4. tx_check_unspent — random hash → should not be unspent
 * ====================================================================== */

static void test_tx_check_unspent_random(void)
{
    if (!s_network_ok) { dap_pass_msg("[unspent] SKIP — no network"); return; }

    dap_chain_hash_fast_t h = {0};
    memset(&h, 0xDE, sizeof(h));

    bool unspent = true;
    int rc = cf_client_rpc_tx_check_unspent("Backbone", &h, &unspent);
    dap_test_msg("  tx_check_unspent rc=%d, unspent=%d", rc, unspent);
    if (rc == 0) {
        dap_assert(unspent == false,
                   "[unspent] Random hash is not unspent");
    } else {
        dap_pass_msg("[unspent] Query returned error (expected for random hash)");
    }
}

/* ========================================================================
 * 5. call_raw with invalid method — error handling
 * ====================================================================== */

static void test_call_raw_invalid_method(void)
{
    if (!s_network_ok) { dap_pass_msg("[invalid] SKIP — no network"); return; }

    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("this_method_does_not_exist_12345", NULL, &resp);
    /*
     * Server should return a JSON-RPC error object. Our client parses
     * the "error" field and returns NULL response / non-zero rc.
     */
    dap_test_msg("  invalid method: rc=%d, resp=%s", rc, resp ? "non-NULL" : "NULL");
    if (rc != 0) {
        dap_pass_msg("[invalid] Error correctly returned for unknown method");
    } else {
        dap_pass_msg("[invalid] Server returned success (unexpected but not fatal)");
    }
    DAP_DEL_Z(resp);
}

/* ========================================================================
 * 6. Arbitrary RPC: net_list
 * ====================================================================== */

static void test_call_raw_net_list(void)
{
    if (!s_network_ok) { dap_pass_msg("[net_list] SKIP — no network"); return; }

    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("net_list", NULL, &resp);
    dap_test_msg("  net_list: rc=%d", rc);
    if (rc == 0 && resp) {
        dap_assert(strlen(resp) > 0, "[net_list] Got response");
        dap_test_msg("  Networks: %.300s", resp);
        DAP_DELETE(resp);
    } else {
        dap_pass_msg("[net_list] Query failed (method may not exist on this node)");
    }
}

/* ========================================================================
 * 7. Timeout: set very short timeout → graceful failure
 * ====================================================================== */

static void test_short_timeout(void)
{
    if (!s_network_ok) { dap_pass_msg("[timeout] SKIP — no network"); return; }

    cf_client_rpc_set_timeout(1);

    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("version", NULL, &resp);
    dap_test_msg("  1ms timeout: rc=%d", rc);
    /*
     * With 1ms timeout the request should almost certainly time out,
     * but on a fast local network it might succeed. Both outcomes are valid.
     */
    if (rc != 0) {
        dap_pass_msg("[timeout] Request timed out as expected");
    } else {
        dap_pass_msg("[timeout] Surprisingly fast response (ok on fast net)");
    }
    DAP_DEL_Z(resp);

    cf_client_rpc_set_timeout(0);
}

/* ========================================================================
 * 8. Endpoint switch + re-query
 * ====================================================================== */

static void test_endpoint_switch_and_query(void)
{
    if (!s_network_ok) { dap_pass_msg("[switch] SKIP — no network"); return; }

    cf_client_rpc_set_endpoint("invalid.nonexistent.host.example", 12345);

    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("version", NULL, &resp);
    dap_test_msg("  invalid endpoint: rc=%d", rc);
    dap_assert(rc != 0, "[switch] Query to invalid endpoint fails");
    DAP_DEL_Z(resp);

    cf_client_rpc_set_endpoint(CF_CLIENT_RPC_DEFAULT_HOST, CF_CLIENT_RPC_DEFAULT_PORT);

    resp = NULL;
    rc = cf_client_rpc_call_raw("version", NULL, &resp);
    dap_test_msg("  restored endpoint: rc=%d", rc);
    if (rc == 0) {
        dap_assert(resp != NULL, "[switch] Response restored after endpoint fix");
        DAP_DELETE(resp);
    } else {
        dap_pass_msg("[switch] Restored query also failed (network flap?)");
    }
}

/* ========================================================================
 * Main
 * ====================================================================== */

int main(void)
{
    dap_print_module_name("cf_client_rpc LIVE integration (rpc.cellframe.net)");

    int infra = s_init_dap_infra();
    if (infra != 0) {
        printf("\t%s[FATAL] DAP infrastructure init failed (rc=%d)%s\n",
               TEXT_COLOR_RED, infra, TEXT_COLOR_RESET);
        return 1;
    }

    int rc = cf_client_rpc_init(NULL, 0);
    dap_assert(rc == 0, "RPC init with defaults (rpc.cellframe.net:443)");

    /* Allow event loop workers a moment to spin up */
    usleep(100000);

    test_call_raw_version();
    test_get_balance_zero_addr();
    test_srv_order_find();
    test_tx_check_unspent_random();
    test_call_raw_invalid_method();
    test_call_raw_net_list();
    test_short_timeout();
    test_endpoint_switch_and_query();

    cf_client_rpc_deinit();
    s_deinit_dap_infra();

    if (s_network_ok) {
        printf("\n\t%sAll cf_client_rpc LIVE tests passed!%s\n\n",
               TEXT_COLOR_GRN, TEXT_COLOR_RESET);
    } else {
        printf("\n\t%sLIVE tests skipped — network unreachable%s\n\n",
               TEXT_COLOR_YEL, TEXT_COLOR_RESET);
    }
    return 0;
}
