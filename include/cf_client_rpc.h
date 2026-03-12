/**
 * @file cf_client_rpc.h
 * @brief Universal Cellframe JSON-RPC 2.0 client
 *
 * Generic RPC client for Cellframe network. No service-specific logic.
 * Default endpoint: rpc.cellframe.net:443
 *
 * @copyright (c) 2025-2026 Cellframe Network
 */

#ifndef CF_CLIENT_RPC_H
#define CF_CLIENT_RPC_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "dap_chain_common.h"
#include "dap_chain_datum.h"
#include "dap_chain_datum_tx.h"
#include "dap_hash.h"
#include "dap_math_ops.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CF_CLIENT_RPC_DEFAULT_HOST    "rpc.cellframe.net"
#define CF_CLIENT_RPC_DEFAULT_PORT    443
#define CF_CLIENT_RPC_DEFAULT_TIMEOUT 15000

typedef void (*cf_client_rpc_callback_t)(int a_error_code, const void *a_data,
                                          size_t a_data_size, void *a_arg);

int  cf_client_rpc_init(const char *a_host, uint16_t a_port);
void cf_client_rpc_deinit(void);
bool cf_client_rpc_is_initialized(void);

int  cf_client_rpc_set_endpoint(const char *a_host, uint16_t a_port);
void cf_client_rpc_get_endpoint(char *a_buf, size_t a_buf_size, uint16_t *a_port);
void cf_client_rpc_set_timeout(uint32_t a_timeout_ms);

/* --- Blockchain queries -------------------------------------------------- */

int cf_client_rpc_get_balance(const char *a_net_name,
                               const dap_chain_addr_t *a_addr,
                               const char *a_token,
                               uint256_t *a_balance);

int cf_client_rpc_mempool_add(const char *a_net_name,
                               const char *a_chain_name,
                               const dap_chain_datum_t *a_datum,
                               size_t a_datum_size,
                               dap_chain_hash_fast_t *a_hash_out);

int cf_client_rpc_tx_check_unspent(const char *a_net_name,
                                    const dap_chain_hash_fast_t *a_tx_hash,
                                    bool *a_is_unspent);

/**
 * @brief Find service orders on the network
 * @param a_net_name   Network name
 * @param a_direction  "sell" or "buy"
 * @param a_srv_uid_hex Service UID hex string (e.g. "0x0000000000000001")
 * @param a_node_addr_str  Node address filter (NULL = any)
 * @param a_response   Output: raw JSON response (caller frees with DAP_DELETE)
 * @return 0 on success
 */
int cf_client_rpc_srv_order_find(const char *a_net_name,
                                  const char *a_direction,
                                  const char *a_srv_uid_hex,
                                  const char *a_node_addr_str,
                                  char **a_response);

/**
 * @brief Execute arbitrary JSON-RPC method
 * @param a_method   Method name
 * @param a_params   JSON params string (NULL = empty array)
 * @param a_response Output: response JSON string (caller frees with DAP_DELETE)
 * @return 0 on success
 */
int cf_client_rpc_call_raw(const char *a_method,
                            const char *a_params,
                            char **a_response);

#ifdef __cplusplus
}
#endif

#endif /* CF_CLIENT_RPC_H */
