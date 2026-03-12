/**
 * @file test_cf_client_signer_builtin.c
 * @brief Unit tests for cf_client_signer BUILTIN mode via --wrap mocked SDK
 *
 * All wallet/crypto SDK calls are intercepted via DAP_MOCK_DECLARE + dap_mock_autowrap.
 * The mocks return fake but structurally valid objects, allowing us to test
 * the signer's dispatch logic, resource lifecycle, and error propagation
 * without real wallet files.
 *
 * Tests:
 *  1. sign_tx via builtin — wallet opened, key obtained, sign_item called, wallet closed
 *  2. sign_receipt via builtin — wallet opened, key obtained, receipt_sign_add, wallet closed
 *  3. get_pkey_hash via builtin — wallet → key → pkey → hash
 *  4. get_addr via builtin — wallet → wallet_get_addr
 *  5. Wallet open failure → sign_tx returns error
 *  6. Key retrieval failure → sign_tx returns error
 *  7. add_sign_item failure → sign_tx returns error
 */

#include "dap_test.h"
#include "dap_mock.h"
#include "cf_client_signer.h"
#include "dap_chain_wallet.h"
#include "dap_chain_datum_tx.h"
#include "dap_chain_datum_tx_receipt.h"
#include "dap_enc_key.h"
#include "dap_pkey.h"

#include <string.h>
#include <stdlib.h>

/* Re-declare the same mocks so we get access to g_mock_* pointers */
DAP_MOCK_DECLARE(dap_chain_wallet_open);
DAP_MOCK_DECLARE(dap_chain_wallet_get_key);
DAP_MOCK_DECLARE(dap_chain_wallet_close);
DAP_MOCK_DECLARE(dap_chain_wallet_get_addr);
DAP_MOCK_DECLARE(dap_enc_key_delete);
DAP_MOCK_DECLARE(dap_chain_datum_tx_add_sign_item);
DAP_MOCK_DECLARE(dap_chain_datum_tx_get_size);
DAP_MOCK_DECLARE(dap_chain_datum_tx_receipt_sign_add);
DAP_MOCK_DECLARE(dap_pkey_from_enc_key);
DAP_MOCK_DECLARE(dap_pkey_get_hash);

static void s_init_builtin_signer(void)
{
    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_BUILTIN;
    strncpy(cfg.builtin.wallet_name, "test_wallet",
            sizeof(cfg.builtin.wallet_name) - 1);
    strncpy(cfg.builtin.wallets_path, "/tmp/test_wallets",
            sizeof(cfg.builtin.wallets_path) - 1);
    cf_client_signer_init(&cfg);
}

static void s_enable_all_mocks(void)
{
    DAP_MOCK_ENABLE(dap_chain_wallet_open);
    DAP_MOCK_ENABLE(dap_chain_wallet_get_key);
    DAP_MOCK_ENABLE(dap_chain_wallet_close);
    DAP_MOCK_ENABLE(dap_chain_wallet_get_addr);
    DAP_MOCK_ENABLE(dap_enc_key_delete);
    DAP_MOCK_ENABLE(dap_chain_datum_tx_add_sign_item);
    DAP_MOCK_ENABLE(dap_chain_datum_tx_get_size);
    DAP_MOCK_ENABLE(dap_chain_datum_tx_receipt_sign_add);
    DAP_MOCK_ENABLE(dap_pkey_from_enc_key);
    DAP_MOCK_ENABLE(dap_pkey_get_hash);
}

static void s_reset_all_mocks(void)
{
    DAP_MOCK_RESET(dap_chain_wallet_open);
    DAP_MOCK_RESET(dap_chain_wallet_get_key);
    DAP_MOCK_RESET(dap_chain_wallet_close);
    DAP_MOCK_RESET(dap_chain_wallet_get_addr);
    DAP_MOCK_RESET(dap_enc_key_delete);
    DAP_MOCK_RESET(dap_chain_datum_tx_add_sign_item);
    DAP_MOCK_RESET(dap_chain_datum_tx_get_size);
    DAP_MOCK_RESET(dap_chain_datum_tx_receipt_sign_add);
    DAP_MOCK_RESET(dap_pkey_from_enc_key);
    DAP_MOCK_RESET(dap_pkey_get_hash);
}

/* ========================================================================
 * 1. sign_tx via builtin — happy path
 * ====================================================================== */

static void test_builtin_sign_tx(void)
{
    s_reset_all_mocks();
    s_enable_all_mocks();
    s_init_builtin_signer();

    dap_chain_datum_tx_t tx = {0};
    tx.header.ts_created = 1234567890;
    dap_chain_datum_tx_t *signed_tx = NULL;
    size_t signed_sz = 0;

    int rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &signed_tx, &signed_sz);
    dap_assert(rc == 0, "[sign_tx] Succeeds");
    dap_assert(signed_tx != NULL, "[sign_tx] Output not NULL");

    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_open) == 1,
               "[sign_tx] wallet_open called once");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_get_key) == 1,
               "[sign_tx] wallet_get_key called once");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_datum_tx_add_sign_item) == 1,
               "[sign_tx] add_sign_item called once");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_enc_key_delete) == 1,
               "[sign_tx] enc_key_delete called once");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_close) == 1,
               "[sign_tx] wallet_close called once");

    DAP_DELETE(signed_tx);
    cf_client_signer_deinit();
}

/* ========================================================================
 * 2. sign_receipt via builtin — happy path
 * ====================================================================== */

static void test_builtin_sign_receipt(void)
{
    s_reset_all_mocks();
    s_enable_all_mocks();
    s_init_builtin_signer();

    uint8_t rbuf[64] = {0};
    memset(rbuf, 0x55, sizeof(rbuf));

    dap_chain_datum_tx_receipt_t *sr =
        cf_client_signer_sign_receipt((dap_chain_datum_tx_receipt_t*)rbuf,
                                      sizeof(rbuf));
    dap_assert(sr != NULL, "[sign_receipt] Returns non-NULL");

    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_open) == 1,
               "[sign_receipt] wallet_open called");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_get_key) == 1,
               "[sign_receipt] wallet_get_key called");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_datum_tx_receipt_sign_add) == 1,
               "[sign_receipt] receipt_sign_add called");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_close) == 1,
               "[sign_receipt] wallet_close called");

    free(sr);
    cf_client_signer_deinit();
}

/* ========================================================================
 * 3. get_pkey_hash via builtin
 * ====================================================================== */

static void test_builtin_get_pkey_hash(void)
{
    s_reset_all_mocks();
    s_enable_all_mocks();
    s_init_builtin_signer();

    dap_hash_fast_t h = {0};
    int rc = cf_client_signer_get_pkey_hash(&h);
    dap_assert(rc == 0, "[pkey_hash] Succeeds");

    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_open) == 1,
               "[pkey_hash] wallet_open called");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_pkey_from_enc_key) == 1,
               "[pkey_hash] pkey_from_enc_key called");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_pkey_get_hash) == 1,
               "[pkey_hash] pkey_get_hash called");

    uint8_t expected = 0xAB;
    dap_assert(((uint8_t*)&h)[0] == expected,
               "[pkey_hash] Hash filled by mock (0xAB pattern)");

    cf_client_signer_deinit();
}

/* ========================================================================
 * 4. get_addr via builtin
 * ====================================================================== */

static void test_builtin_get_addr(void)
{
    s_reset_all_mocks();
    s_enable_all_mocks();
    s_init_builtin_signer();

    dap_chain_addr_t addr = {0};
    dap_chain_net_id_t net_id = {.uint64 = 0x1234};
    int rc = cf_client_signer_get_addr(net_id, &addr);
    dap_assert(rc == 0, "[get_addr] Succeeds");

    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_open) == 1,
               "[get_addr] wallet_open called");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_get_addr) == 1,
               "[get_addr] wallet_get_addr called");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_close) == 1,
               "[get_addr] wallet_close called");

    cf_client_signer_deinit();
}

/* ========================================================================
 * 5. Wallet open failure → sign_tx error
 * ====================================================================== */

static void test_builtin_wallet_open_fail(void)
{
    s_reset_all_mocks();
    s_enable_all_mocks();

    DAP_MOCK_SET_RETURN(dap_chain_wallet_open, NULL);

    s_init_builtin_signer();

    dap_chain_datum_tx_t tx = {0};
    dap_chain_datum_tx_t *out = NULL;
    size_t out_sz = 0;

    int rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    dap_assert(rc != 0, "[wallet_fail] sign_tx returns error");
    dap_assert(out == NULL, "[wallet_fail] No output");

    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_open) == 1,
               "[wallet_fail] wallet_open attempted");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_get_key) == 0,
               "[wallet_fail] wallet_get_key NOT called");

    cf_client_signer_deinit();
}

/* ========================================================================
 * 6. Key retrieval failure → sign_tx error
 * ====================================================================== */

static void test_builtin_get_key_fail(void)
{
    s_reset_all_mocks();
    s_enable_all_mocks();

    DAP_MOCK_SET_RETURN(dap_chain_wallet_get_key, NULL);

    s_init_builtin_signer();

    dap_chain_datum_tx_t tx = {0};
    dap_chain_datum_tx_t *out = NULL;
    size_t out_sz = 0;

    int rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    dap_assert(rc != 0, "[key_fail] sign_tx returns error");
    dap_assert(out == NULL, "[key_fail] No output");

    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_open) == 1,
               "[key_fail] wallet opened");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_get_key) == 1,
               "[key_fail] get_key attempted");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_close) == 1,
               "[key_fail] wallet closed on error path");

    cf_client_signer_deinit();
}

/* ========================================================================
 * 7. add_sign_item failure → sign_tx error
 * ====================================================================== */

static void test_builtin_add_sign_fail(void)
{
    s_reset_all_mocks();
    s_enable_all_mocks();

    DAP_MOCK_SET_RETURN(dap_chain_datum_tx_add_sign_item, (void*)(intptr_t)(-1));

    s_init_builtin_signer();

    dap_chain_datum_tx_t tx = {0};
    dap_chain_datum_tx_t *out = NULL;
    size_t out_sz = 0;

    int rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    dap_assert(rc != 0, "[sign_fail] sign_tx returns error");

    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_datum_tx_add_sign_item) == 1,
               "[sign_fail] add_sign_item attempted");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_enc_key_delete) == 1,
               "[sign_fail] key deleted on error path");
    dap_assert(DAP_MOCK_GET_CALL_COUNT(dap_chain_wallet_close) == 1,
               "[sign_fail] wallet closed on error path");

    cf_client_signer_deinit();
}

/* ========================================================================
 * Main
 * ====================================================================== */

int main(void)
{
    dap_print_module_name("cf_client_signer BUILTIN (mocked SDK)");

    test_builtin_sign_tx();
    test_builtin_sign_receipt();
    test_builtin_get_pkey_hash();
    test_builtin_get_addr();
    test_builtin_wallet_open_fail();
    test_builtin_get_key_fail();
    test_builtin_add_sign_fail();

    printf("\n\t%sAll cf_client_signer BUILTIN tests passed!%s\n\n",
           TEXT_COLOR_GRN, TEXT_COLOR_RESET);
    return 0;
}
