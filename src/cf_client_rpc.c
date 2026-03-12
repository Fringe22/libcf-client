/**
 * @file cf_client_rpc.c
 * @brief Universal Cellframe JSON-RPC 2.0 client
 * @copyright (c) 2025-2026 Cellframe Network
 */

#include "cf_client_rpc.h"
#include "dap_client_http.h"
#include "dap_common.h"
#include "dap_strfuncs.h"
#include "dap_enc_base64.h"
#include "dap_worker.h"
#include "dap_events.h"

#include <json-c/json.h>
#include <string.h>
#include <pthread.h>

#define LOG_TAG "cf_client_rpc"

static struct {
    bool initialized;
    char host[256];
    uint16_t port;
    uint32_t timeout_ms;
    pthread_mutex_t mutex;
    uint64_t request_id;
} s_rpc = {0};

typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t  cond;
    bool done;
    int  error_code;
    void *response_data;
    size_t response_size;
    http_status_code_t status_code;
} rpc_sync_ctx_t;

static uint64_t s_next_id(void)
{
    pthread_mutex_lock(&s_rpc.mutex);
    uint64_t l_id = ++s_rpc.request_id;
    pthread_mutex_unlock(&s_rpc.mutex);
    return l_id;
}

static char* s_build_request(const char *a_method, json_object *a_params)
{
    json_object *l_r = json_object_new_object();
    json_object_object_add(l_r, "jsonrpc", json_object_new_string("2.0"));
    json_object_object_add(l_r, "method",  json_object_new_string(a_method));
    json_object_object_add(l_r, "params",  a_params ? json_object_get(a_params)
                                                     : json_object_new_array());
    json_object_object_add(l_r, "id", json_object_new_int64((int64_t)s_next_id()));
    const char *l_s = json_object_to_json_string_ext(l_r, JSON_C_TO_STRING_PLAIN);
    char *l_out = dap_strdup(l_s);
    json_object_put(l_r);
    return l_out;
}

static void s_cb_response(void *a_body, size_t a_size,
                           void *a_arg, http_status_code_t a_status)
{
    rpc_sync_ctx_t *c = (rpc_sync_ctx_t *)a_arg;
    if (!c) return;
    pthread_mutex_lock(&c->mutex);
    c->status_code = a_status;
    if (a_body && a_size) {
        c->response_data = DAP_DUP_SIZE(a_body, a_size + 1);
        if (c->response_data) {
            ((char*)c->response_data)[a_size] = '\0';
            c->response_size = a_size;
        }
    }
    c->error_code = 0;
    c->done = true;
    pthread_cond_signal(&c->cond);
    pthread_mutex_unlock(&c->mutex);
}

static void s_cb_error(int a_err, void *a_arg)
{
    rpc_sync_ctx_t *c = (rpc_sync_ctx_t *)a_arg;
    if (!c) return;
    pthread_mutex_lock(&c->mutex);
    c->error_code = a_err ? a_err : -1;
    c->done = true;
    pthread_cond_signal(&c->cond);
    pthread_mutex_unlock(&c->mutex);
}

static json_object* s_call_sync(const char *a_method, json_object *a_params)
{
    char *l_body = s_build_request(a_method, a_params);
    if (!l_body) return NULL;

    rpc_sync_ctx_t l_ctx = {
        .mutex = PTHREAD_MUTEX_INITIALIZER,
        .cond  = PTHREAD_COND_INITIALIZER
    };

    dap_worker_t *l_w = dap_events_worker_get_auto();
    if (!l_w) { DAP_DELETE(l_body); return NULL; }

    dap_client_http_request_custom(l_w, s_rpc.host, s_rpc.port,
        "POST", "application/json", "/",
        l_body, strlen(l_body), NULL,
        s_cb_response, s_cb_error, &l_ctx, NULL,
        (s_rpc.port == 443));
    DAP_DELETE(l_body);

    pthread_mutex_lock(&l_ctx.mutex);
    if (!l_ctx.done) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec  += s_rpc.timeout_ms / 1000;
        ts.tv_nsec += (s_rpc.timeout_ms % 1000) * 1000000;
        if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
        pthread_cond_timedwait(&l_ctx.cond, &l_ctx.mutex, &ts);
    }
    pthread_mutex_unlock(&l_ctx.mutex);

    json_object *l_json = NULL;
    if (l_ctx.done && l_ctx.error_code == 0 && l_ctx.response_data) {
        l_json = json_tokener_parse((const char*)l_ctx.response_data);
        if (l_json) {
            json_object *l_err = NULL;
            if (json_object_object_get_ex(l_json, "error", &l_err) && l_err
                    && json_object_get_type(l_err) != json_type_null) {
                log_it(L_ERROR, "RPC '%s' error: %s", a_method, json_object_to_json_string(l_err));
                json_object_put(l_json);
                l_json = NULL;
            }
        }
    } else if (!l_ctx.done) {
        log_it(L_ERROR, "RPC '%s' timed out", a_method);
    } else {
        log_it(L_ERROR, "RPC '%s' HTTP error %d", a_method, l_ctx.error_code);
    }

    DAP_DEL_Z(l_ctx.response_data);
    pthread_mutex_destroy(&l_ctx.mutex);
    pthread_cond_destroy(&l_ctx.cond);
    return l_json;
}

static json_object* s_result(json_object *a_resp)
{
    json_object *r = NULL;
    json_object_object_get_ex(a_resp, "result", &r);
    return r;
}

/* =========================================================================
 * Public API
 * ======================================================================= */

int cf_client_rpc_init(const char *a_host, uint16_t a_port)
{
    if (s_rpc.initialized) return 0;
    pthread_mutex_init(&s_rpc.mutex, NULL);
    dap_strncpy(s_rpc.host, a_host && *a_host ? a_host : CF_CLIENT_RPC_DEFAULT_HOST,
                sizeof(s_rpc.host) - 1);
    s_rpc.port       = a_port ? a_port : CF_CLIENT_RPC_DEFAULT_PORT;
    s_rpc.timeout_ms = CF_CLIENT_RPC_DEFAULT_TIMEOUT;
    s_rpc.request_id = 0;
    s_rpc.initialized = true;
    log_it(L_NOTICE, "Cellframe RPC client: %s:%u", s_rpc.host, s_rpc.port);
    return 0;
}

void cf_client_rpc_deinit(void)
{
    if (!s_rpc.initialized) return;
    s_rpc.initialized = false;
    pthread_mutex_destroy(&s_rpc.mutex);
}

bool cf_client_rpc_is_initialized(void) { return s_rpc.initialized; }

int cf_client_rpc_set_endpoint(const char *a_host, uint16_t a_port)
{
    if (!a_host || !*a_host) return -1;
    pthread_mutex_lock(&s_rpc.mutex);
    dap_strncpy(s_rpc.host, a_host, sizeof(s_rpc.host) - 1);
    if (a_port) s_rpc.port = a_port;
    pthread_mutex_unlock(&s_rpc.mutex);
    log_it(L_NOTICE, "RPC endpoint → %s:%u", s_rpc.host, s_rpc.port);
    return 0;
}

void cf_client_rpc_get_endpoint(char *a_buf, size_t a_buf_size, uint16_t *a_port)
{
    pthread_mutex_lock(&s_rpc.mutex);
    if (a_buf && a_buf_size) dap_strncpy(a_buf, s_rpc.host, a_buf_size - 1);
    if (a_port) *a_port = s_rpc.port;
    pthread_mutex_unlock(&s_rpc.mutex);
}

void cf_client_rpc_set_timeout(uint32_t a_ms)
{
    pthread_mutex_lock(&s_rpc.mutex);
    s_rpc.timeout_ms = a_ms ? a_ms : CF_CLIENT_RPC_DEFAULT_TIMEOUT;
    pthread_mutex_unlock(&s_rpc.mutex);
}

int cf_client_rpc_get_balance(const char *a_net, const dap_chain_addr_t *a_addr,
                               const char *a_token, uint256_t *a_balance)
{
    if (!a_net || !a_addr || !a_token || !a_balance || !s_rpc.initialized) return -1;

    const char *l_addr = dap_chain_addr_to_str_static(a_addr);

    json_object *p = json_object_new_array();
    json_object_array_add(p, json_object_new_string(a_net));
    json_object_array_add(p, json_object_new_string(l_addr));
    json_object_array_add(p, json_object_new_string(a_token));

    json_object *resp = s_call_sync("wallet_info", p);
    json_object_put(p);
    if (!resp) return -2;

    json_object *r = s_result(resp), *b = NULL;
    *a_balance = uint256_0;
    if (r && json_object_object_get_ex(r, "balance", &b)) {
        const char *s = json_object_get_string(b);
        if (s) *a_balance = dap_chain_balance_scan(s);
    }
    json_object_put(resp);
    return 0;
}

int cf_client_rpc_mempool_add(const char *a_net, const char *a_chain,
                               const dap_chain_datum_t *a_datum, size_t a_datum_size,
                               dap_chain_hash_fast_t *a_hash_out)
{
    if (!a_net || !a_datum || !a_datum_size || !s_rpc.initialized) return -1;
    const char *chain = a_chain ? a_chain : "main";

    size_t b64len = DAP_ENC_BASE64_ENCODE_SIZE(a_datum_size);
    char *b64 = DAP_NEW_Z_SIZE(char, b64len + 1);
    if (!b64) return -2;
    size_t enc = dap_enc_base64_encode(a_datum, a_datum_size, b64, DAP_ENC_DATA_TYPE_B64);
    b64[enc] = '\0';

    json_object *p = json_object_new_array();
    json_object_array_add(p, json_object_new_string(a_net));
    json_object_array_add(p, json_object_new_string(chain));
    json_object_array_add(p, json_object_new_string(b64));

    json_object *resp = s_call_sync("mempool_add_datum", p);
    json_object_put(p);
    DAP_DELETE(b64);
    if (!resp) return -3;

    if (a_hash_out) {
        json_object *r = s_result(resp), *h = NULL;
        if (r && json_object_object_get_ex(r, "hash", &h)) {
            const char *s = json_object_get_string(h);
            if (s) dap_chain_hash_fast_from_str(s, a_hash_out);
        }
    }
    json_object_put(resp);
    return 0;
}

int cf_client_rpc_tx_check_unspent(const char *a_net,
                                    const dap_chain_hash_fast_t *a_hash,
                                    bool *a_unspent)
{
    if (!a_net || !a_hash || !a_unspent || !s_rpc.initialized) return -1;

    char hs[DAP_CHAIN_HASH_FAST_STR_SIZE] = {0};
    dap_chain_hash_fast_to_str_do(a_hash, hs);

    json_object *p = json_object_new_array();
    json_object_array_add(p, json_object_new_string(a_net));
    json_object_array_add(p, json_object_new_string(hs));

    json_object *resp = s_call_sync("tx_find", p);
    json_object_put(p);
    *a_unspent = false;
    if (!resp) return -2;

    json_object *r = s_result(resp), *st = NULL;
    if (r && json_object_object_get_ex(r, "status", &st)) {
        const char *s = json_object_get_string(st);
        if (s && strcmp(s, "unspent") == 0) *a_unspent = true;
    }
    json_object_put(resp);
    return 0;
}

int cf_client_rpc_srv_order_find(const char *a_net, const char *a_dir,
                                  const char *a_srv_uid_hex,
                                  const char *a_node_str,
                                  char **a_response)
{
    if (!a_net || !a_dir || !a_srv_uid_hex || !a_response || !s_rpc.initialized) return -1;

    json_object *p = json_object_new_array();
    json_object_array_add(p, json_object_new_string(a_net));
    json_object_array_add(p, json_object_new_string(a_dir));
    json_object_array_add(p, json_object_new_string(a_srv_uid_hex));
    if (a_node_str)
        json_object_array_add(p, json_object_new_string(a_node_str));

    json_object *resp = s_call_sync("srv_order_find", p);
    json_object_put(p);
    if (!resp) return -2;

    const char *s = json_object_to_json_string_ext(resp, JSON_C_TO_STRING_PRETTY);
    *a_response = dap_strdup(s);
    json_object_put(resp);
    return 0;
}

int cf_client_rpc_call_raw(const char *a_method, const char *a_params, char **a_response)
{
    if (!a_method || !a_response || !s_rpc.initialized) return -1;

    json_object *p = a_params ? json_tokener_parse(a_params) : NULL;
    json_object *resp = s_call_sync(a_method, p);
    if (p) json_object_put(p);
    if (!resp) return -2;

    const char *s = json_object_to_json_string_ext(resp, JSON_C_TO_STRING_PRETTY);
    *a_response = dap_strdup(s);
    json_object_put(resp);
    return 0;
}
