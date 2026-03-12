/**
 * @file test_cf_client_signer.c
 * @brief Unit tests for cf_client_signer module
 *
 * Tests:
 *  - Init/deinit lifecycle
 *  - Type query
 *  - Idempotent init
 *  - External callback: sign_tx (tracked via dap_mock)
 *  - External callback: sign_receipt (tracked via dap_mock)
 *  - Reconfiguration via set_config
 *  - Operations on uninitialized signer
 *  - NULL argument guards
 *  - External signer with missing callbacks
 */

#include "dap_test.h"
#include "dap_mock.h"
#include "cf_client_signer.h"
#include "dap_common.h"
#include "dap_chain_datum_tx.h"

#include <string.h>

/* ========================================================================
 * Mock external callbacks via dap_mock framework
 * ====================================================================== */

static dap_mock_function_state_t *s_mock_sign_tx = NULL;
static dap_mock_function_state_t *s_mock_sign_receipt = NULL;

static int s_cb_sign_tx(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                         dap_chain_datum_tx_t **a_out, size_t *a_out_size,
                         void *a_user_data)
{
    void *l_args[] = {(void*)a_tx, (void*)(intptr_t)a_size,
                      (void*)a_out, (void*)a_out_size, a_user_data};
    dap_mock_record_call(s_mock_sign_tx, l_args, 5, NULL);

    if (!a_tx || !a_out || !a_out_size) return -1;

    size_t out_sz = a_size + 1;
    *a_out = (dap_chain_datum_tx_t*)calloc(1, out_sz);
    if (!*a_out) return -2;
    memcpy(*a_out, a_tx, a_size);
    ((uint8_t*)*a_out)[a_size] = 0xAA;
    *a_out_size = out_sz;
    return 0;
}

static dap_chain_datum_tx_receipt_t* s_cb_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_receipt, size_t a_size, void *a_user_data)
{
    void *l_args[] = {(void*)a_receipt, (void*)(intptr_t)a_size, a_user_data};
    dap_mock_record_call(s_mock_sign_receipt, l_args, 3, NULL);

    if (!a_receipt) return NULL;
    size_t out_sz = a_size + 1;
    dap_chain_datum_tx_receipt_t *out = (dap_chain_datum_tx_receipt_t*)calloc(1, out_sz);
    if (!out) return NULL;
    memcpy(out, a_receipt, a_size);
    ((uint8_t*)out)[a_size] = 0xBB;
    return out;
}

static void s_mock_init(void)
{
    dap_mock_init();
    s_mock_sign_tx      = dap_mock_register("ext_sign_tx");
    s_mock_sign_receipt  = dap_mock_register("ext_sign_receipt");
}

static void s_mock_cleanup(void)
{
    dap_mock_reset_all();
}

/* ========================================================================
 * Init / Deinit lifecycle
 * ====================================================================== */

static void test_signer_init_external(void)
{
    s_mock_cleanup();

    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg.external.sign_tx = s_cb_sign_tx;
    cfg.external.sign_receipt = s_cb_sign_receipt;
    cfg.external.user_data = (void*)0xDEAD;

    int rc = cf_client_signer_init(&cfg);
    dap_assert(rc == 0, "Signer init with external config succeeds");
    dap_assert(cf_client_signer_get_type() == CF_CLIENT_SIGNER_EXTERNAL,
               "Type is EXTERNAL after init");

    cf_client_signer_deinit();
}

static void test_signer_init_null(void)
{
    int rc = cf_client_signer_init(NULL);
    dap_assert(rc != 0, "Signer init with NULL config fails");
}

static void test_signer_double_init(void)
{
    cf_client_signer_config_t cfg1 = {0};
    cfg1.type = CF_CLIENT_SIGNER_EXTERNAL;

    cf_client_signer_config_t cfg2 = {0};
    cfg2.type = CF_CLIENT_SIGNER_BUILTIN;

    int rc1 = cf_client_signer_init(&cfg1);
    dap_assert(rc1 == 0, "First signer init succeeds");

    int rc2 = cf_client_signer_init(&cfg2);
    dap_assert(rc2 == 0, "Second signer init returns 0 (idempotent)");
    dap_assert(cf_client_signer_get_type() == CF_CLIENT_SIGNER_EXTERNAL,
               "Double init keeps first config");

    cf_client_signer_deinit();
}

static void test_signer_double_deinit(void)
{
    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cf_client_signer_init(&cfg);
    cf_client_signer_deinit();
    cf_client_signer_deinit();
    dap_pass_msg("Double deinit doesn't crash");
}

/* ========================================================================
 * External signer callbacks (tracked via dap_mock)
 * ====================================================================== */

static void test_external_sign_tx(void)
{
    s_mock_cleanup();

    int marker = 42;
    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg.external.sign_tx = s_cb_sign_tx;
    cfg.external.user_data = &marker;
    cf_client_signer_init(&cfg);

    dap_chain_datum_tx_t tx = {0};
    tx.header.ts_created = 1234567890;
    size_t tx_size = sizeof(tx);

    dap_chain_datum_tx_t *signed_tx = NULL;
    size_t signed_size = 0;

    int rc = cf_client_signer_sign_tx(&tx, tx_size, &signed_tx, &signed_size);
    dap_assert(rc == 0, "External sign_tx succeeds");
    dap_assert(dap_mock_get_call_count(s_mock_sign_tx) == 1,
               "sign_tx callback tracked once by mock framework");

    dap_assert(signed_tx != NULL, "Signed TX is not NULL");
    dap_assert(signed_size == tx_size + 1, "Signed TX is original + 1 byte");
    dap_assert(((uint8_t*)signed_tx)[tx_size] == 0xAA,
               "Signature byte appended");
    dap_assert(signed_tx->header.ts_created == 1234567890,
               "Original TX data preserved");

    /* Verify user_data was passed via recorded args */
    dap_mock_call_record_t *last = dap_mock_get_last_call(s_mock_sign_tx);
    dap_assert(last != NULL, "Last call record exists");
    dap_assert(last->args[4] == &marker,
               "user_data passed correctly (checked via mock call record)");

    free(signed_tx);
    cf_client_signer_deinit();
}

static void test_external_sign_receipt(void)
{
    s_mock_cleanup();

    int marker = 99;
    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg.external.sign_receipt = s_cb_sign_receipt;
    cfg.external.user_data = &marker;
    cf_client_signer_init(&cfg);

    uint8_t receipt_buf[64] = {0};
    memset(receipt_buf, 0x55, sizeof(receipt_buf));
    dap_chain_datum_tx_receipt_t *receipt = (dap_chain_datum_tx_receipt_t*)receipt_buf;

    dap_chain_datum_tx_receipt_t *signed_r =
        cf_client_signer_sign_receipt(receipt, sizeof(receipt_buf));

    dap_assert(signed_r != NULL, "External sign_receipt returns non-NULL");
    dap_assert(dap_mock_get_call_count(s_mock_sign_receipt) == 1,
               "sign_receipt callback tracked once by mock framework");
    dap_assert(((uint8_t*)signed_r)[sizeof(receipt_buf)] == 0xBB,
               "Signature byte appended");

    dap_mock_call_record_t *last = dap_mock_get_last_call(s_mock_sign_receipt);
    dap_assert(last != NULL, "Last call record exists");
    dap_assert(last->args[2] == &marker,
               "user_data passed correctly");

    free(signed_r);
    cf_client_signer_deinit();
}

static void test_external_multiple_calls(void)
{
    s_mock_cleanup();

    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg.external.sign_tx = s_cb_sign_tx;
    cf_client_signer_init(&cfg);

    dap_chain_datum_tx_t tx = {0};
    dap_chain_datum_tx_t *out = NULL;
    size_t out_sz = 0;

    for (int i = 0; i < 5; i++) {
        out = NULL; out_sz = 0;
        cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
        free(out);
    }

    dap_assert(dap_mock_get_call_count(s_mock_sign_tx) == 5,
               "sign_tx callback tracked 5 times");

    cf_client_signer_deinit();
}

static void test_external_missing_callbacks(void)
{
    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cf_client_signer_init(&cfg);

    dap_chain_datum_tx_t tx = {0};
    dap_chain_datum_tx_t *out = NULL;
    size_t out_sz = 0;
    int rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    dap_assert(rc != 0, "sign_tx fails with missing callback");
    dap_assert(out == NULL, "No output when callback missing");

    dap_chain_datum_tx_receipt_t r = {0};
    dap_chain_datum_tx_receipt_t *sr = cf_client_signer_sign_receipt(&r, sizeof(r));
    dap_assert(sr == NULL, "sign_receipt returns NULL with missing callback");

    cf_client_signer_deinit();
}

/* ========================================================================
 * Reconfiguration
 * ====================================================================== */

static void test_signer_reconfig(void)
{
    s_mock_cleanup();

    cf_client_signer_config_t cfg1 = {0};
    cfg1.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg1.external.sign_tx = s_cb_sign_tx;
    cf_client_signer_init(&cfg1);
    dap_assert(cf_client_signer_get_type() == CF_CLIENT_SIGNER_EXTERNAL,
               "Initially EXTERNAL");

    cf_client_signer_config_t cfg2 = {0};
    cfg2.type = CF_CLIENT_SIGNER_BUILTIN;
    strncpy(cfg2.builtin.wallet_name, "test_wallet", sizeof(cfg2.builtin.wallet_name) - 1);

    int rc = cf_client_signer_set_config(&cfg2);
    dap_assert(rc == 0, "set_config succeeds");
    dap_assert(cf_client_signer_get_type() == CF_CLIENT_SIGNER_BUILTIN,
               "Type changed to BUILTIN after reconfig");

    cf_client_signer_deinit();
}

static void test_signer_set_config_null(void)
{
    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cf_client_signer_init(&cfg);

    int rc = cf_client_signer_set_config(NULL);
    dap_assert(rc != 0, "set_config(NULL) fails");

    cf_client_signer_deinit();
}

/* ========================================================================
 * Operations on uninitialized signer
 * ====================================================================== */

static void test_signer_uninit_operations(void)
{
    dap_chain_datum_tx_t tx = {0};
    dap_chain_datum_tx_t *out = NULL;
    size_t out_sz = 0;
    int rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    dap_assert(rc != 0, "sign_tx fails when not initialized");

    dap_chain_datum_tx_receipt_t r = {0};
    dap_chain_datum_tx_receipt_t *sr = cf_client_signer_sign_receipt(&r, sizeof(r));
    dap_assert(sr == NULL, "sign_receipt returns NULL when not initialized");

    dap_hash_fast_t h = {0};
    rc = cf_client_signer_get_pkey_hash(&h);
    dap_assert(rc != 0, "get_pkey_hash fails when not initialized");

    dap_chain_addr_t addr = {0};
    dap_chain_net_id_t net_id = {0};
    rc = cf_client_signer_get_addr(net_id, &addr);
    dap_assert(rc != 0, "get_addr fails when not initialized");
}

/* ========================================================================
 * NULL argument guards
 * ====================================================================== */

static void test_signer_null_args(void)
{
    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg.external.sign_tx = s_cb_sign_tx;
    cf_client_signer_init(&cfg);

    int rc = cf_client_signer_sign_tx(NULL, 0, NULL, NULL);
    dap_assert(rc != 0, "sign_tx(NULL, ...) fails");

    dap_chain_datum_tx_receipt_t *sr = cf_client_signer_sign_receipt(NULL, 0);
    dap_assert(sr == NULL, "sign_receipt(NULL, ...) returns NULL");

    rc = cf_client_signer_get_pkey_hash(NULL);
    dap_assert(rc != 0, "get_pkey_hash(NULL) fails");

    rc = cf_client_signer_get_addr((dap_chain_net_id_t){0}, NULL);
    dap_assert(rc != 0, "get_addr(_, NULL) fails");

    cf_client_signer_deinit();
}

/* ========================================================================
 * Main
 * ====================================================================== */

int main(void)
{
    dap_print_module_name("cf_client_signer");

    s_mock_init();

    test_signer_init_external();
    test_signer_init_null();
    test_signer_double_init();
    test_signer_double_deinit();
    test_external_sign_tx();
    test_external_sign_receipt();
    test_external_multiple_calls();
    test_external_missing_callbacks();
    test_signer_reconfig();
    test_signer_set_config_null();
    test_signer_uninit_operations();
    test_signer_null_args();

    dap_mock_deinit();

    printf("\n\t%sAll cf_client_signer tests passed!%s\n\n",
           TEXT_COLOR_GRN, TEXT_COLOR_RESET);
    return 0;
}
