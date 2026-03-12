/**
 * @file cf_client.c
 * @brief High-level Cellframe network client
 *
 * Dispatches blockchain operations to local SDK or public RPC
 * depending on the active mode (full-node vs. lite).
 *
 * @copyright (c) 2025-2026 Cellframe Network
 */

#include "cf_client.h"
#include "cf_client_rpc.h"
#include "cf_client_signer.h"

#include "dap_chain_net.h"
#include "dap_chain_ledger.h"
#include "dap_chain_mempool.h"
#include "dap_chain_wallet.h"
#include "dap_chain_net_srv.h"
#include "dap_chain_datum_tx.h"
#include "dap_chain_net_tx.h"
#include "dap_pkey.h"
#include "dap_common.h"
#include "dap_strfuncs.h"
#include "dap_time.h"
#include "dap_config.h"

#include <json-c/json.h>
#include <string.h>
#include <pthread.h>

#define LOG_TAG "cf_client"

static struct {
    bool initialized;
    cf_client_mode_t mode;
    pthread_mutex_t mutex;
} s_cl = {0};

static bool s_full_node_available(void)
{
    const char *nets[] = {"Backbone", "KelVPN", "Raiden", "Keller", NULL};
    for (size_t i = 0; nets[i]; i++)
        if (dap_chain_net_by_name(nets[i])) return true;
    return false;
}

int cf_client_init(const cf_client_params_t *a_params)
{
    if (s_cl.initialized) return 0;
    pthread_mutex_init(&s_cl.mutex, NULL);

    cf_client_mode_t mode = a_params ? a_params->mode : CF_CLIENT_MODE_AUTO;
    if (mode == CF_CLIENT_MODE_AUTO)
        mode = s_full_node_available() ? CF_CLIENT_MODE_FULL_NODE : CF_CLIENT_MODE_LITE_RPC;
    s_cl.mode = mode;

    if (mode == CF_CLIENT_MODE_LITE_RPC) {
        const char *h = a_params ? a_params->rpc_host : NULL;
        uint16_t p   = a_params ? a_params->rpc_port : 0;
        if (cf_client_rpc_init(h, p) != 0) return -1;
    }

    if (a_params) {
        if (cf_client_signer_init(&a_params->signer) != 0)
            return -2;
    }

    s_cl.initialized = true;
    log_it(L_NOTICE, "Cellframe client: mode=%s",
           mode == CF_CLIENT_MODE_FULL_NODE ? "full-node" : "lite-rpc");
    return 0;
}

void cf_client_deinit(void)
{
    if (!s_cl.initialized) return;
    cf_client_signer_deinit();
    if (s_cl.mode == CF_CLIENT_MODE_LITE_RPC)
        cf_client_rpc_deinit();
    s_cl.initialized = false;
    pthread_mutex_destroy(&s_cl.mutex);
}

cf_client_mode_t cf_client_get_mode(void)   { return s_cl.mode; }
bool cf_client_is_lite(void)                 { return s_cl.mode == CF_CLIENT_MODE_LITE_RPC; }

/* === Balance ============================================================ */

int cf_client_get_balance(const char *a_net, const dap_chain_addr_t *a_addr,
                           const char *a_token, uint256_t *a_balance)
{
    if (!a_net || !a_addr || !a_token || !a_balance) return -1;

    if (s_cl.mode == CF_CLIENT_MODE_FULL_NODE) {
        dap_ledger_t *l = dap_ledger_by_net_name(a_net);
        if (!l) return -2;
        *a_balance = dap_ledger_calc_balance(l, a_addr, a_token);
        return 0;
    }
    return cf_client_rpc_get_balance(a_net, a_addr, a_token, a_balance);
}

/* === Conditional TX ===================================================== */

int cf_client_create_cond_tx(const char *a_net, const char *a_token,
                              uint256_t a_value,
                              dap_chain_net_srv_uid_t a_srv_uid,
                              dap_chain_net_srv_price_unit_uid_t a_unit_type,
                              const void *a_cond, size_t a_cond_size,
                              dap_chain_hash_fast_t *a_hash_out)
{
    if (!a_net || !a_token || !a_hash_out) return -1;

    /* Full-node + builtin signer — direct SDK path */
    if (s_cl.mode == CF_CLIENT_MODE_FULL_NODE
            && cf_client_signer_get_type() == CF_CLIENT_SIGNER_BUILTIN) {
        dap_chain_net_t *net = dap_chain_net_by_name(a_net);
        if (!net) return -2;

        dap_hash_fast_t pkey_h = {};
        if (cf_client_signer_get_pkey_hash(&pkey_h) != 0) return -3;

        dap_chain_wallet_t *w = dap_chain_wallet_open(
            "default", dap_chain_wallet_get_path(g_config), NULL);
        if (!w) return -4;
        dap_enc_key_t *k = dap_chain_wallet_get_key(w, 0);
        if (!k) { dap_chain_wallet_close(w); return -5; }

        uint256_t zero = {};
        char *hs = dap_chain_mempool_tx_create_cond(
            net, k, &pkey_h, a_token, a_value, zero,
            a_unit_type, a_srv_uid, zero, a_cond, a_cond_size, "hex");
        dap_enc_key_delete(k);
        dap_chain_wallet_close(w);
        if (!hs) return -6;

        dap_chain_hash_fast_from_str(hs, a_hash_out);
        DAP_DELETE(hs);
        return 0;
    }

    /* Lite-RPC or non-builtin signer — request remote cond TX creation */
    dap_chain_net_id_t net_id = {};
    if (s_cl.mode == CF_CLIENT_MODE_FULL_NODE) {
        dap_chain_net_t *net = dap_chain_net_by_name(a_net);
        if (net) net_id = net->pub.id;
    }

    dap_chain_addr_t addr_from = {};
    if (cf_client_signer_get_addr(net_id, &addr_from) != 0) return -10;

    const char *addr_s = dap_chain_addr_to_str_static(&addr_from);

    char *val_s = dap_chain_balance_print(a_value);
    char uid_s[32];
    snprintf(uid_s, sizeof(uid_s), "0x%016" DAP_UINT64_FORMAT_x, a_srv_uid.uint64);

    char *params = dap_strdup_printf("[\"%s\",\"%s\",\"%s\",\"%s\",\"%s\"]",
                                      a_net, addr_s, a_token, val_s ? val_s : "0", uid_s);
    DAP_DEL_Z(val_s);

    char *resp = NULL;
    int rc = cf_client_rpc_call_raw("tx_create_cond", params, &resp);
    DAP_DELETE(params);
    if (rc || !resp) return -20;

    json_object *j = json_tokener_parse(resp);
    DAP_DELETE(resp);
    if (!j) return -21;

    json_object *res = NULL, *ho = NULL;
    rc = -22;
    if (json_object_object_get_ex(j, "result", &res)
            && json_object_object_get_ex(res, "hash", &ho)) {
        const char *s = json_object_get_string(ho);
        if (s) { dap_chain_hash_fast_from_str(s, a_hash_out); rc = 0; }
    }
    json_object_put(j);
    return rc;
}

/* === TX unspent check =================================================== */

bool cf_client_is_tx_unspent(const char *a_net, const dap_chain_hash_fast_t *a_hash)
{
    if (!a_net || !a_hash) return false;

    if (s_cl.mode == CF_CLIENT_MODE_FULL_NODE) {
        dap_chain_net_t *net = dap_chain_net_by_name(a_net);
        if (!net) return false;
        return dap_chain_net_get_tx_by_hash(net, a_hash, TX_SEARCH_TYPE_NET_UNSPENT) != NULL;
    }

    bool unspent = false;
    cf_client_rpc_tx_check_unspent(a_net, a_hash, &unspent);
    return unspent;
}

/* === Receipt signing ==================================================== */

dap_chain_datum_tx_receipt_t* cf_client_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_r, size_t a_size)
{
    return cf_client_signer_sign_receipt(a_r, a_size);
}

/* === Runtime RPC endpoint change ======================================== */

int cf_client_set_rpc_endpoint(const char *a_host, uint16_t a_port)
{
    if (s_cl.mode != CF_CLIENT_MODE_LITE_RPC) return -1;
    return cf_client_rpc_set_endpoint(a_host, a_port);
}
