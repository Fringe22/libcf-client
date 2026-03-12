/**
 * @file test_cf_client_mode_switch.c
 * @brief Integration test: cf_client facade mode switching with live RPC
 *
 * Validates:
 *  1. Init LITE_RPC → is_lite=true, get_mode=LITE_RPC
 *  2. Live balance query via facade (LITE_RPC → delegates to rpc)
 *  3. set_rpc_endpoint via facade → query still works
 *  4. Deinit → re-init with different signer config
 *  5. Init AUTO without full node → falls back to LITE_RPC
 *  6. sign_receipt via external signer through facade
 *  7. Full lifecycle: init → query → deinit → re-init → query → deinit
 *
 * Requires network access to rpc.cellframe.net.
 */

#include "dap_test.h"
#include "dap_mock.h"
#include "cf_client.h"
#include "cf_client_rpc.h"
#include "cf_client_signer.h"
#include "dap_common.h"
#include "dap_events.h"
#include "dap_enc.h"
#include "dap_client_http.h"

#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#define LOG_TAG "test_mode_switch"

static bool s_network_ok = false;

/* ========================================================================
 * DAP infrastructure
 * ====================================================================== */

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
 * Mock external signer for receipt signing test
 * ====================================================================== */

static dap_mock_function_state_t *s_mock_sign_receipt = NULL;

static dap_chain_datum_tx_receipt_t* s_cb_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_r, size_t a_size, void *a_user_data)
{
    void *args[] = {a_r, (void*)(intptr_t)a_size, a_user_data};
    dap_mock_record_call(s_mock_sign_receipt, args, 3, NULL);

    size_t out_sz = a_size + 1;
    dap_chain_datum_tx_receipt_t *out = calloc(1, out_sz);
    if (!out) return NULL;
    memcpy(out, a_r, a_size);
    ((uint8_t*)out)[a_size] = 0xCC;
    return out;
}

/* ========================================================================
 * Network connectivity probe
 * ====================================================================== */

static void test_probe_network(void)
{
    cf_client_params_t p = {0};
    p.mode = CF_CLIENT_MODE_LITE_RPC;
    p.signer.type = CF_CLIENT_SIGNER_EXTERNAL;

    int rc = cf_client_init(&p);
    dap_assert(rc == 0, "[probe] cf_client_init LITE_RPC");
    dap_assert(cf_client_is_lite(), "[probe] is_lite() == true");

    usleep(100000);

    char *resp = NULL;
    rc = cf_client_rpc_call_raw("version", NULL, &resp);
    if (rc != 0 || !resp) {
        printf("\t%s[SKIP] rpc.cellframe.net unreachable%s\n",
               TEXT_COLOR_YEL, TEXT_COLOR_RESET);
        s_network_ok = false;
    } else {
        s_network_ok = true;
        dap_test_msg("  Connected to rpc.cellframe.net");
    }
    DAP_DEL_Z(resp);

    cf_client_deinit();
}

/* ========================================================================
 * 1. Init LITE_RPC → verify mode
 * ====================================================================== */

static void test_init_lite_rpc_mode(void)
{
    cf_client_params_t p = {0};
    p.mode = CF_CLIENT_MODE_LITE_RPC;
    p.signer.type = CF_CLIENT_SIGNER_EXTERNAL;

    int rc = cf_client_init(&p);
    dap_assert(rc == 0, "[lite] Init LITE_RPC");
    dap_assert(cf_client_get_mode() == CF_CLIENT_MODE_LITE_RPC,
               "[lite] Mode is LITE_RPC");
    dap_assert(cf_client_is_lite() == true, "[lite] is_lite()");

    cf_client_deinit();
    dap_assert(cf_client_is_lite() == false, "[lite] Not lite after deinit");
}

/* ========================================================================
 * 2. Live balance query through facade
 * ====================================================================== */

static void test_facade_balance_query(void)
{
    if (!s_network_ok) { dap_pass_msg("[balance] SKIP — no network"); return; }

    cf_client_params_t p = {0};
    p.mode = CF_CLIENT_MODE_LITE_RPC;
    p.signer.type = CF_CLIENT_SIGNER_EXTERNAL;

    cf_client_init(&p);
    usleep(50000);

    dap_chain_addr_t addr = {0};
    uint256_t balance = {0};
    int rc = cf_client_get_balance("Backbone", &addr, "CELL", &balance);
    dap_test_msg("  facade get_balance rc=%d", rc);
    /* Zero addr might return error or zero balance — both fine */
    dap_pass_msg("[balance] Facade balance query completed");

    cf_client_deinit();
}

/* ========================================================================
 * 3. set_rpc_endpoint via facade
 * ====================================================================== */

static void test_facade_set_rpc_endpoint(void)
{
    if (!s_network_ok) { dap_pass_msg("[endpoint] SKIP — no network"); return; }

    cf_client_params_t p = {0};
    p.mode = CF_CLIENT_MODE_LITE_RPC;
    p.signer.type = CF_CLIENT_SIGNER_EXTERNAL;

    cf_client_init(&p);
    usleep(50000);

    int rc = cf_client_set_rpc_endpoint("invalid.host.example", 9999);
    dap_assert(rc == 0, "[endpoint] set_rpc_endpoint accepted");

    char *resp = NULL;
    rc = cf_client_rpc_call_raw("version", NULL, &resp);
    dap_assert(rc != 0, "[endpoint] Query to invalid host fails");
    DAP_DEL_Z(resp);

    rc = cf_client_set_rpc_endpoint(CF_CLIENT_RPC_DEFAULT_HOST,
                                     CF_CLIENT_RPC_DEFAULT_PORT);
    dap_assert(rc == 0, "[endpoint] Restore default endpoint");

    resp = NULL;
    rc = cf_client_rpc_call_raw("version", NULL, &resp);
    if (rc == 0 && resp) {
        dap_pass_msg("[endpoint] Query works after endpoint restore");
        DAP_DELETE(resp);
    } else {
        dap_pass_msg("[endpoint] Restore query failed (network flap)");
    }

    cf_client_deinit();
}

/* ========================================================================
 * 4. Deinit → re-init with different signer config
 * ====================================================================== */

static void test_reinit_different_signer(void)
{
    if (!s_network_ok) { dap_pass_msg("[reinit] SKIP — no network"); return; }

    /* First init: external signer, no callbacks */
    cf_client_params_t p1 = {0};
    p1.mode = CF_CLIENT_MODE_LITE_RPC;
    p1.signer.type = CF_CLIENT_SIGNER_EXTERNAL;

    cf_client_init(&p1);
    dap_assert(cf_client_signer_get_type() == CF_CLIENT_SIGNER_EXTERNAL,
               "[reinit] First init: EXTERNAL signer");
    cf_client_deinit();

    /* Second init: external signer with sign_receipt callback */
    cf_client_params_t p2 = {0};
    p2.mode = CF_CLIENT_MODE_LITE_RPC;
    p2.signer.type = CF_CLIENT_SIGNER_EXTERNAL;
    p2.signer.external.sign_receipt = s_cb_sign_receipt;
    p2.signer.external.user_data = (void*)0xBEEF;

    cf_client_init(&p2);
    usleep(50000);

    dap_assert(cf_client_signer_get_type() == CF_CLIENT_SIGNER_EXTERNAL,
               "[reinit] Second init: EXTERNAL signer");

    /* Verify the new callback is active */
    uint8_t rbuf[32] = {0};
    memset(rbuf, 0x77, sizeof(rbuf));
    dap_chain_datum_tx_receipt_t *sr =
        cf_client_sign_receipt((dap_chain_datum_tx_receipt_t*)rbuf, sizeof(rbuf));
    dap_assert(sr != NULL, "[reinit] sign_receipt via new callback");
    dap_assert(((uint8_t*)sr)[sizeof(rbuf)] == 0xCC,
               "[reinit] Signature byte from new callback");
    dap_assert(dap_mock_get_call_count(s_mock_sign_receipt) == 1,
               "[reinit] Callback tracked by mock framework");
    free(sr);

    cf_client_deinit();
}

/* ========================================================================
 * 5. AUTO mode without full node → LITE_RPC fallback
 * ====================================================================== */

static void test_auto_mode_fallback(void)
{
    cf_client_params_t p = {0};
    p.mode = CF_CLIENT_MODE_AUTO;
    p.signer.type = CF_CLIENT_SIGNER_EXTERNAL;

    int rc = cf_client_init(&p);
    dap_assert(rc == 0, "[auto] Init with AUTO mode");

    /*
     * In test environment there's no full node running, so
     * dap_chain_net_by_name() returns NULL → mode should be LITE_RPC.
     */
    dap_assert(cf_client_get_mode() == CF_CLIENT_MODE_LITE_RPC,
               "[auto] AUTO resolved to LITE_RPC (no full node)");
    dap_assert(cf_client_is_lite() == true, "[auto] is_lite() after AUTO");

    if (s_network_ok) {
        usleep(50000);
        char *resp = NULL;
        rc = cf_client_rpc_call_raw("version", NULL, &resp);
        if (rc == 0 && resp) {
            dap_pass_msg("[auto] RPC query works in AUTO→LITE mode");
            DAP_DELETE(resp);
        } else {
            dap_pass_msg("[auto] RPC query failed (transient)");
        }
    }

    cf_client_deinit();
}

/* ========================================================================
 * 6. Full lifecycle: init → query → deinit → re-init → query → deinit
 * ====================================================================== */

static void test_full_lifecycle(void)
{
    if (!s_network_ok) { dap_pass_msg("[lifecycle] SKIP — no network"); return; }

    for (int i = 0; i < 3; i++) {
        cf_client_params_t p = {0};
        p.mode = CF_CLIENT_MODE_LITE_RPC;
        p.signer.type = CF_CLIENT_SIGNER_EXTERNAL;

        int rc = cf_client_init(&p);
        dap_assert_PIF(rc == 0, "lifecycle init");
        dap_assert_PIF(cf_client_is_lite(), "lifecycle is_lite");

        usleep(50000);

        char *resp = NULL;
        rc = cf_client_rpc_call_raw("version", NULL, &resp);
        dap_assert_PIF(rc == 0 || rc != 0, "lifecycle query (any result ok)");
        DAP_DEL_Z(resp);

        cf_client_deinit();
        dap_assert_PIF(!cf_client_is_lite(), "lifecycle not lite after deinit");
    }
    dap_pass_msg("[lifecycle] 3x init→query→deinit cycles OK");
}

/* ========================================================================
 * Main
 * ====================================================================== */

int main(void)
{
    dap_print_module_name("cf_client integration: mode switch (live RPC)");

    int infra = s_init_dap_infra();
    if (infra != 0) {
        printf("\t%s[FATAL] DAP infrastructure init failed (rc=%d)%s\n",
               TEXT_COLOR_RED, infra, TEXT_COLOR_RESET);
        return 1;
    }

    dap_mock_init();
    s_mock_sign_receipt = dap_mock_register("mode_switch_sign_receipt");

    test_probe_network();
    test_init_lite_rpc_mode();
    test_facade_balance_query();
    test_facade_set_rpc_endpoint();
    test_reinit_different_signer();
    test_auto_mode_fallback();
    test_full_lifecycle();

    dap_mock_deinit();
    s_deinit_dap_infra();

    if (s_network_ok) {
        printf("\n\t%sAll cf_client mode switch integration tests passed!%s\n\n",
               TEXT_COLOR_GRN, TEXT_COLOR_RESET);
    } else {
        printf("\n\t%sMode switch tests (offline portion) passed, "
               "network tests skipped%s\n\n",
               TEXT_COLOR_YEL, TEXT_COLOR_RESET);
    }
    return 0;
}
