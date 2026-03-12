/**
 * @file test_cf_client.c
 * @brief Unit tests for cf_client high-level facade
 *
 * Tests:
 *  - Deinit before init (no crash)
 *  - Mode query before init
 *  - is_lite before init
 *  - set_rpc_endpoint before init
 *  - sign_receipt before init
 *  - NULL argument guards for get_balance, create_cond_tx, is_tx_unspent
 */

#include "dap_test.h"
#include "cf_client.h"
#include "dap_common.h"

#include <string.h>

/* ========================================================================
 * Lifecycle edge cases (no SDK init, so we test only guard paths)
 * ====================================================================== */

static void test_deinit_before_init(void)
{
    cf_client_deinit();
    dap_pass_msg("cf_client_deinit before init doesn't crash");
}

static void test_mode_before_init(void)
{
    cf_client_mode_t m = cf_client_get_mode();
    dap_assert(m == CF_CLIENT_MODE_AUTO,
               "Mode is AUTO (zero-value) before init");
}

static void test_is_lite_before_init(void)
{
    bool lite = cf_client_is_lite();
    dap_assert(lite == false,
               "is_lite returns false before init (mode=AUTO=0 != LITE_RPC)");
}

/* ========================================================================
 * NULL argument guards (these work even without full init)
 * ====================================================================== */

static void test_get_balance_null_args(void)
{
    uint256_t bal = {0};
    dap_chain_addr_t addr = {0};

    int rc = cf_client_get_balance(NULL, &addr, "CELL", &bal);
    dap_assert(rc != 0, "get_balance(NULL net) fails");

    rc = cf_client_get_balance("Backbone", NULL, "CELL", &bal);
    dap_assert(rc != 0, "get_balance(NULL addr) fails");

    rc = cf_client_get_balance("Backbone", &addr, NULL, &bal);
    dap_assert(rc != 0, "get_balance(NULL token) fails");

    rc = cf_client_get_balance("Backbone", &addr, "CELL", NULL);
    dap_assert(rc != 0, "get_balance(NULL balance out) fails");
}

static void test_create_cond_tx_null_args(void)
{
    dap_chain_hash_fast_t h = {0};
    dap_chain_net_srv_uid_t uid = {0};
    dap_chain_net_srv_price_unit_uid_t unit = {0};
    uint256_t val = {0};

    int rc = cf_client_create_cond_tx(NULL, "CELL", val, uid, unit, NULL, 0, &h);
    dap_assert(rc != 0, "create_cond_tx(NULL net) fails");

    rc = cf_client_create_cond_tx("Backbone", NULL, val, uid, unit, NULL, 0, &h);
    dap_assert(rc != 0, "create_cond_tx(NULL token) fails");

    rc = cf_client_create_cond_tx("Backbone", "CELL", val, uid, unit, NULL, 0, NULL);
    dap_assert(rc != 0, "create_cond_tx(NULL hash_out) fails");
}

static void test_is_tx_unspent_null_args(void)
{
    dap_chain_hash_fast_t h = {0};

    bool r = cf_client_is_tx_unspent(NULL, &h);
    dap_assert(r == false, "is_tx_unspent(NULL net) returns false");

    r = cf_client_is_tx_unspent("Backbone", NULL);
    dap_assert(r == false, "is_tx_unspent(NULL hash) returns false");
}

static void test_sign_receipt_before_init(void)
{
    dap_chain_datum_tx_receipt_t r = {0};
    dap_chain_datum_tx_receipt_t *sr = cf_client_sign_receipt(&r, sizeof(r));
    dap_assert(sr == NULL,
               "sign_receipt returns NULL when signer not initialized");
}

static void test_set_rpc_endpoint_before_init(void)
{
    int rc = cf_client_set_rpc_endpoint("host", 443);
    dap_assert(rc != 0,
               "set_rpc_endpoint fails when not in lite mode");
}

/* ========================================================================
 * Main
 * ====================================================================== */

int main(void)
{
    dap_print_module_name("cf_client");

    test_deinit_before_init();
    test_mode_before_init();
    test_is_lite_before_init();
    test_get_balance_null_args();
    test_create_cond_tx_null_args();
    test_is_tx_unspent_null_args();
    test_sign_receipt_before_init();
    test_set_rpc_endpoint_before_init();

    printf("\n\t%sAll cf_client tests passed!%s\n\n",
           TEXT_COLOR_GRN, TEXT_COLOR_RESET);
    return 0;
}
