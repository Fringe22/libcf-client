/**
 * @file test_cf_client_signer_builtin_mocks.c
 * @brief --wrap mock wrappers for SDK wallet/crypto functions
 *        used by cf_client_signer builtin path
 */

#include "dap_mock.h"
#include "dap_common.h"
#include "dap_chain_wallet.h"
#include "dap_chain_datum_tx.h"
#include "dap_chain_datum_tx_receipt.h"
#include "dap_enc_key.h"
#include "dap_pkey.h"

#include <string.h>
#include <stdlib.h>

/* ========================================================================
 * Mock Declarations (scanned by dap_mock_autowrap)
 * ====================================================================== */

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

/* ========================================================================
 * Fake objects returned by mocks
 * ====================================================================== */

static dap_chain_wallet_t s_fake_wallet = {0};
static dap_enc_key_t s_fake_key = {0};
static dap_pkey_t s_fake_pkey = {0};
static dap_chain_addr_t s_fake_addr = {0};

/* ========================================================================
 * Custom Wrapper Implementations
 * ====================================================================== */

DAP_MOCK_WRAPPER_CUSTOM(dap_chain_wallet_t*, dap_chain_wallet_open,
    PARAM(const char*, a_wallet_name),
    PARAM(const char*, a_wallets_path),
    PARAM(unsigned int*, a_out_stat))
{
    void *l_args[] = {(void*)a_wallet_name, (void*)a_wallets_path, a_out_stat};
    if (dap_mock_prepare_call(g_mock_dap_chain_wallet_open, l_args, 3))
        return &s_fake_wallet;
    return __real_dap_chain_wallet_open(a_wallet_name, a_wallets_path, a_out_stat);
}

DAP_MOCK_WRAPPER_CUSTOM(dap_enc_key_t*, dap_chain_wallet_get_key,
    PARAM(dap_chain_wallet_t*, a_wallet),
    PARAM(uint32_t, a_key_idx))
{
    void *l_args[] = {a_wallet, (void*)(intptr_t)a_key_idx};
    if (dap_mock_prepare_call(g_mock_dap_chain_wallet_get_key, l_args, 2))
        return &s_fake_key;
    return __real_dap_chain_wallet_get_key(a_wallet, a_key_idx);
}

DAP_MOCK_WRAPPER_CUSTOM(void, dap_chain_wallet_close,
    PARAM(dap_chain_wallet_t*, a_wallet))
{
    void *l_args[] = {a_wallet};
    if (dap_mock_prepare_call(g_mock_dap_chain_wallet_close, l_args, 1))
        return;
    __real_dap_chain_wallet_close(a_wallet);
}

DAP_MOCK_WRAPPER_CUSTOM(dap_chain_addr_t*, dap_chain_wallet_get_addr,
    PARAM(dap_chain_wallet_t*, a_wallet),
    PARAM(dap_chain_net_id_t, a_net_id))
{
    void *l_args[] = {a_wallet, (void*)(intptr_t)a_net_id.uint64};
    if (dap_mock_prepare_call(g_mock_dap_chain_wallet_get_addr, l_args, 2))
        return &s_fake_addr;
    return __real_dap_chain_wallet_get_addr(a_wallet, a_net_id);
}

DAP_MOCK_WRAPPER_CUSTOM(void, dap_enc_key_delete,
    PARAM(dap_enc_key_t*, a_key))
{
    void *l_args[] = {a_key};
    if (dap_mock_prepare_call(g_mock_dap_enc_key_delete, l_args, 1))
        return;
    __real_dap_enc_key_delete(a_key);
}

DAP_MOCK_WRAPPER_CUSTOM(int, dap_chain_datum_tx_add_sign_item,
    PARAM(dap_chain_datum_tx_t**, a_tx),
    PARAM(dap_enc_key_t*, a_key))
{
    void *l_args[] = {a_tx, a_key};
    if (dap_mock_prepare_call(g_mock_dap_chain_datum_tx_add_sign_item, l_args, 2))
        return 1;
    return __real_dap_chain_datum_tx_add_sign_item(a_tx, a_key);
}

DAP_MOCK_WRAPPER_CUSTOM(size_t, dap_chain_datum_tx_get_size,
    PARAM(dap_chain_datum_tx_t*, a_tx))
{
    void *l_args[] = {a_tx};
    if (dap_mock_prepare_call(g_mock_dap_chain_datum_tx_get_size, l_args, 1))
        return sizeof(dap_chain_datum_tx_t) + 64;
    return __real_dap_chain_datum_tx_get_size(a_tx);
}

DAP_MOCK_WRAPPER_CUSTOM(dap_chain_datum_tx_receipt_t*, dap_chain_datum_tx_receipt_sign_add,
    PARAM(dap_chain_datum_tx_receipt_t*, a_receipt),
    PARAM(dap_enc_key_t*, a_key))
{
    void *l_args[] = {a_receipt, a_key};
    if (dap_mock_prepare_call(g_mock_dap_chain_datum_tx_receipt_sign_add, l_args, 2)) {
        size_t sz = sizeof(dap_chain_datum_tx_receipt_t) + 64;
        dap_chain_datum_tx_receipt_t *out = calloc(1, sz);
        if (out && a_receipt)
            memcpy(out, a_receipt, sizeof(dap_chain_datum_tx_receipt_t));
        return out;
    }
    return __real_dap_chain_datum_tx_receipt_sign_add(a_receipt, a_key);
}

DAP_MOCK_WRAPPER_CUSTOM(dap_pkey_t*, dap_pkey_from_enc_key,
    PARAM(dap_enc_key_t*, a_key))
{
    void *l_args[] = {a_key};
    if (dap_mock_prepare_call(g_mock_dap_pkey_from_enc_key, l_args, 1)) {
        dap_pkey_t *pk = calloc(1, sizeof(dap_pkey_t));
        if (pk) *pk = s_fake_pkey;
        return pk;
    }
    return __real_dap_pkey_from_enc_key(a_key);
}

DAP_MOCK_WRAPPER_CUSTOM(bool, dap_pkey_get_hash,
    PARAM(dap_pkey_t*, a_pkey),
    PARAM(dap_chain_hash_fast_t*, a_out_hash))
{
    void *l_args[] = {a_pkey, a_out_hash};
    if (dap_mock_prepare_call(g_mock_dap_pkey_get_hash, l_args, 2)) {
        if (a_out_hash)
            memset(a_out_hash, 0xAB, sizeof(*a_out_hash));
        return true;
    }
    return __real_dap_pkey_get_hash(a_pkey, a_out_hash);
}
