/**
 * @file cf_client_signer.c
 * @brief Pluggable transaction/receipt signing
 * @copyright (c) 2025-2026 Cellframe Network
 */

#include "cf_client_signer.h"
#include "cf_client_rpc.h"
#include "dap_chain_wallet.h"
#include "dap_pkey.h"
#include "dap_common.h"
#include "dap_strfuncs.h"
#include "dap_enc_base64.h"
#include "dap_config.h"

#include <string.h>
#include <pthread.h>
#include <json-c/json.h>

#define LOG_TAG "cf_client_signer"

static struct {
    bool initialized;
    cf_client_signer_config_t cfg;
    dap_enc_key_t *delegated_key;      // Not owned — lifecycle managed by caller
    pthread_mutex_t mutex;
} s_sig = {0};

/* === Builtin wallet helpers ============================================= */

static dap_chain_wallet_t* s_wallet_open(void)
{
    return dap_chain_wallet_open(s_sig.cfg.builtin.wallet_name,
                                  s_sig.cfg.builtin.wallets_path, NULL);
}

static int s_builtin_sign_tx(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                              dap_chain_datum_tx_t **a_out, size_t *a_out_size)
{
    dap_chain_wallet_t *w = s_wallet_open();
    if (!w) { log_it(L_ERROR, "Wallet '%s' open failed", s_sig.cfg.builtin.wallet_name); return -1; }

    dap_enc_key_t *k = dap_chain_wallet_get_key(w, 0);
    if (!k) { dap_chain_wallet_close(w); return -2; }

    dap_chain_datum_tx_t *tx = DAP_DUP_SIZE(a_tx, a_size);
    if (!tx) { dap_enc_key_delete(k); dap_chain_wallet_close(w); return -3; }

    int rc = dap_chain_datum_tx_add_sign_item(&tx, k);
    dap_enc_key_delete(k);
    dap_chain_wallet_close(w);
    if (rc != 1) { DAP_DELETE(tx); return -4; }

    *a_out = tx;
    *a_out_size = dap_chain_datum_tx_get_size(tx);
    return 0;
}

static dap_chain_datum_tx_receipt_t* s_builtin_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_r, size_t a_size)
{
    (void)a_size;
    dap_chain_wallet_t *w = s_wallet_open();
    if (!w) return NULL;
    dap_enc_key_t *k = dap_chain_wallet_get_key(w, 0);
    if (!k) { dap_chain_wallet_close(w); return NULL; }
    dap_chain_datum_tx_receipt_t *out = dap_chain_datum_tx_receipt_sign_add(a_r, k);
    dap_enc_key_delete(k);
    dap_chain_wallet_close(w);
    return out;
}

static int s_builtin_get_pkey_hash(dap_hash_fast_t *a_h)
{
    dap_chain_wallet_t *w = s_wallet_open();
    if (!w) return -1;
    dap_enc_key_t *k = dap_chain_wallet_get_key(w, 0);
    if (!k) { dap_chain_wallet_close(w); return -2; }
    dap_pkey_t *pk = dap_pkey_from_enc_key(k);
    dap_enc_key_delete(k);
    dap_chain_wallet_close(w);
    if (!pk) return -3;
    dap_pkey_get_hash(pk, a_h);
    DAP_DELETE(pk);
    return 0;
}

static int s_builtin_get_addr(dap_chain_net_id_t a_net_id, dap_chain_addr_t *a_out)
{
    dap_chain_wallet_t *w = s_wallet_open();
    if (!w) return -1;
    dap_chain_addr_t *a = dap_chain_wallet_get_addr(w, a_net_id);
    dap_chain_wallet_close(w);
    if (!a) return -2;
    *a_out = *a;
    return 0;
}

/* === Remote node via RPC ================================================ */

static int s_remote_sign_tx(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                             dap_chain_datum_tx_t **a_out, size_t *a_out_size)
{
    size_t b64len = DAP_ENC_BASE64_ENCODE_SIZE(a_size);
    char *b64 = DAP_NEW_Z_SIZE(char, b64len + 1);
    if (!b64) return -1;
    size_t enc = dap_enc_base64_encode(a_tx, a_size, b64, DAP_ENC_DATA_TYPE_B64);
    b64[enc] = '\0';

    char *params = dap_strdup_printf("[\"%s\", \"%s\"]",
                                      s_sig.cfg.remote_node.wallet_name, b64);
    DAP_DELETE(b64);

    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("tx_sign", params, &resp);
    DAP_DELETE(params);
    if (rc || !resp) return -2;

    json_object *j = json_tokener_parse(resp);
    DAP_DELETE(resp);
    if (!j) return -3;

    json_object *res = NULL, *sb = NULL;
    if (!json_object_object_get_ex(j, "result", &res)
            || !json_object_object_get_ex(res, "signed_tx", &sb)) {
        json_object_put(j);
        return -4;
    }
    const char *s = json_object_get_string(sb);
    if (!s) { json_object_put(j); return -5; }

    size_t dmax = strlen(s);
    uint8_t *dec = DAP_NEW_Z_SIZE(uint8_t, dmax);
    if (!dec) { json_object_put(j); return -6; }
    size_t dsz = dap_enc_base64_decode(s, strlen(s), dec, DAP_ENC_DATA_TYPE_B64);
    json_object_put(j);
    if (dsz < sizeof(dap_chain_datum_tx_t)) { DAP_DELETE(dec); return -7; }

    *a_out = (dap_chain_datum_tx_t*)dec;
    *a_out_size = dsz;
    return 0;
}

static dap_chain_datum_tx_receipt_t* s_remote_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_r, size_t a_size)
{
    size_t b64len = DAP_ENC_BASE64_ENCODE_SIZE(a_size);
    char *b64 = DAP_NEW_Z_SIZE(char, b64len + 1);
    if (!b64) return NULL;
    size_t enc = dap_enc_base64_encode(a_r, a_size, b64, DAP_ENC_DATA_TYPE_B64);
    b64[enc] = '\0';

    char *params = dap_strdup_printf("[\"%s\", \"%s\"]",
                                      s_sig.cfg.remote_node.wallet_name, b64);
    DAP_DELETE(b64);

    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("receipt_sign", params, &resp);
    DAP_DELETE(params);
    if (rc || !resp) return NULL;

    json_object *j = json_tokener_parse(resp);
    DAP_DELETE(resp);
    if (!j) return NULL;

    json_object *res = NULL, *sb = NULL;
    if (!json_object_object_get_ex(j, "result", &res)
            || !json_object_object_get_ex(res, "signed_receipt", &sb)) {
        json_object_put(j);
        return NULL;
    }
    const char *s = json_object_get_string(sb);
    if (!s) { json_object_put(j); return NULL; }

    size_t dmax = strlen(s);
    uint8_t *dec = DAP_NEW_Z_SIZE(uint8_t, dmax);
    if (!dec) { json_object_put(j); return NULL; }
    size_t dsz = dap_enc_base64_decode(s, strlen(s), dec, DAP_ENC_DATA_TYPE_B64);
    json_object_put(j);
    if (dsz < sizeof(dap_chain_datum_tx_receipt_t)) { DAP_DELETE(dec); return NULL; }

    return (dap_chain_datum_tx_receipt_t*)dec;
}

static int s_remote_get_pkey_hash(dap_hash_fast_t *a_h)
{
    char *params = dap_strdup_printf("[\"%s\"]", s_sig.cfg.remote_node.wallet_name);
    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("wallet_pkey", params, &resp);
    DAP_DELETE(params);
    if (rc || !resp) return -1;

    json_object *j = json_tokener_parse(resp);
    DAP_DELETE(resp);
    if (!j) return -2;

    json_object *res = NULL, *ho = NULL;
    rc = -3;
    if (json_object_object_get_ex(j, "result", &res)
            && json_object_object_get_ex(res, "pkey_hash", &ho)) {
        const char *s = json_object_get_string(ho);
        if (s) { dap_chain_hash_fast_from_str(s, a_h); rc = 0; }
    }
    json_object_put(j);
    return rc;
}

static int s_remote_get_addr(dap_chain_net_id_t a_net_id, dap_chain_addr_t *a_out)
{
    (void)a_net_id;
    char *params = dap_strdup_printf("[\"%s\"]", s_sig.cfg.remote_node.wallet_name);
    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("wallet_info", params, &resp);
    DAP_DELETE(params);
    if (rc || !resp) return -1;

    json_object *j = json_tokener_parse(resp);
    DAP_DELETE(resp);
    if (!j) return -2;

    json_object *res = NULL, *ao = NULL;
    rc = -3;
    if (json_object_object_get_ex(j, "result", &res)
            && json_object_object_get_ex(res, "addr", &ao)) {
        const char *s = json_object_get_string(ao);
        if (s) {
            dap_chain_addr_t *l_parsed = dap_chain_addr_from_str(s);
            if (l_parsed) { *a_out = *l_parsed; DAP_DELETE(l_parsed); rc = 0; }
        }
    }
    json_object_put(j);
    return rc;
}

/* === Delegated key ====================================================== */

static int s_delegated_sign_tx(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                                dap_chain_datum_tx_t **a_out, size_t *a_out_size)
{
    if (!s_sig.delegated_key) { log_it(L_ERROR, "No delegated key set"); return -1; }

    dap_chain_datum_tx_t *tx = DAP_DUP_SIZE(a_tx, a_size);
    if (!tx) return -2;

    int rc = dap_chain_datum_tx_add_sign_item(&tx, s_sig.delegated_key);
    if (rc != 1) { DAP_DELETE(tx); return -3; }

    *a_out = tx;
    *a_out_size = dap_chain_datum_tx_get_size(tx);
    return 0;
}

static dap_chain_datum_tx_receipt_t* s_delegated_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_r, size_t a_size)
{
    (void)a_size;
    if (!s_sig.delegated_key) return NULL;
    return dap_chain_datum_tx_receipt_sign_add(a_r, s_sig.delegated_key);
}

static int s_delegated_get_pkey_hash(dap_hash_fast_t *a_h)
{
    if (!s_sig.delegated_key) return -1;
    dap_pkey_t *pk = dap_pkey_from_enc_key(s_sig.delegated_key);
    if (!pk) return -2;
    dap_pkey_get_hash(pk, a_h);
    DAP_DELETE(pk);
    return 0;
}

/* === Public API ========================================================= */

int cf_client_signer_init(const cf_client_signer_config_t *a_cfg)
{
    if (!a_cfg) return -1;
    if (s_sig.initialized) return 0;
    pthread_mutex_init(&s_sig.mutex, NULL);
    s_sig.cfg = *a_cfg;
    s_sig.initialized = true;
    const char *ts[] = {"builtin-wallet", "external-callback", "remote-node", "delegated-key"};
    log_it(L_NOTICE, "Signer initialized: %s",
           a_cfg->type <= CF_CLIENT_SIGNER_DELEGATED ? ts[a_cfg->type] : "unknown");
    return 0;
}

void cf_client_signer_deinit(void)
{
    if (!s_sig.initialized) return;
    s_sig.initialized = false;
    pthread_mutex_destroy(&s_sig.mutex);
}

int cf_client_signer_set_config(const cf_client_signer_config_t *a_cfg)
{
    if (!a_cfg) return -1;
    pthread_mutex_lock(&s_sig.mutex);
    s_sig.cfg = *a_cfg;
    pthread_mutex_unlock(&s_sig.mutex);
    return 0;
}

cf_client_signer_type_t cf_client_signer_get_type(void)
{
    return s_sig.cfg.type;
}

int cf_client_signer_sign_tx(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                              dap_chain_datum_tx_t **a_out, size_t *a_out_size)
{
    if (!a_tx || !a_out || !a_out_size || !s_sig.initialized) return -1;
    switch (s_sig.cfg.type) {
        case CF_CLIENT_SIGNER_BUILTIN:
            return s_builtin_sign_tx(a_tx, a_size, a_out, a_out_size);
        case CF_CLIENT_SIGNER_EXTERNAL:
            if (s_sig.cfg.external.sign_tx)
                return s_sig.cfg.external.sign_tx(a_tx, a_size, a_out, a_out_size,
                                                   s_sig.cfg.external.user_data);
            return -2;
        case CF_CLIENT_SIGNER_REMOTE_NODE:
            return s_remote_sign_tx(a_tx, a_size, a_out, a_out_size);
        case CF_CLIENT_SIGNER_DELEGATED:
            return s_delegated_sign_tx(a_tx, a_size, a_out, a_out_size);
        default: return -3;
    }
}

dap_chain_datum_tx_receipt_t* cf_client_signer_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_r, size_t a_size)
{
    if (!a_r || !s_sig.initialized) return NULL;
    switch (s_sig.cfg.type) {
        case CF_CLIENT_SIGNER_BUILTIN:
            return s_builtin_sign_receipt(a_r, a_size);
        case CF_CLIENT_SIGNER_EXTERNAL:
            if (s_sig.cfg.external.sign_receipt)
                return s_sig.cfg.external.sign_receipt(a_r, a_size,
                                                        s_sig.cfg.external.user_data);
            return NULL;
        case CF_CLIENT_SIGNER_REMOTE_NODE:
            return s_remote_sign_receipt(a_r, a_size);
        case CF_CLIENT_SIGNER_DELEGATED:
            return s_delegated_sign_receipt(a_r, a_size);
        default: return NULL;
    }
}

int cf_client_signer_get_pkey_hash(dap_hash_fast_t *a_h)
{
    if (!a_h || !s_sig.initialized) return -1;
    switch (s_sig.cfg.type) {
        case CF_CLIENT_SIGNER_BUILTIN:     return s_builtin_get_pkey_hash(a_h);
        case CF_CLIENT_SIGNER_EXTERNAL:    return -2;
        case CF_CLIENT_SIGNER_REMOTE_NODE: return s_remote_get_pkey_hash(a_h);
        case CF_CLIENT_SIGNER_DELEGATED:   return s_delegated_get_pkey_hash(a_h);
        default: return -3;
    }
}

int cf_client_signer_get_addr(dap_chain_net_id_t a_net_id, dap_chain_addr_t *a_out)
{
    if (!a_out || !s_sig.initialized) return -1;
    switch (s_sig.cfg.type) {
        case CF_CLIENT_SIGNER_BUILTIN:     return s_builtin_get_addr(a_net_id, a_out);
        case CF_CLIENT_SIGNER_EXTERNAL:    return -2;
        case CF_CLIENT_SIGNER_REMOTE_NODE: return s_remote_get_addr(a_net_id, a_out);
        case CF_CLIENT_SIGNER_DELEGATED:   return -2;
        default: return -3;
    }
}

int cf_client_signer_set_delegated_key(dap_enc_key_t *a_key)
{
    if (!a_key) return -1;
    pthread_mutex_lock(&s_sig.mutex);
    s_sig.delegated_key = a_key;
    s_sig.cfg.type = CF_CLIENT_SIGNER_DELEGATED;
    pthread_mutex_unlock(&s_sig.mutex);
    log_it(L_NOTICE, "Delegated key set for signer");
    return 0;
}
