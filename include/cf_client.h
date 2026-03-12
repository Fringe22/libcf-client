/**
 * @file cf_client.h
 * @brief High-level Cellframe network client
 *
 * Combines RPC client and signer into a unified facade.
 * Supports two modes:
 *   - CF_CLIENT_MODE_FULL_NODE  — direct SDK access (ledger, mempool)
 *   - CF_CLIENT_MODE_LITE_RPC   — public RPC only, SDK for TX building
 *   - CF_CLIENT_MODE_AUTO       — auto-detect
 *
 * @copyright (c) 2025-2026 Cellframe Network
 */

#ifndef CF_CLIENT_H
#define CF_CLIENT_H

#include <stdint.h>
#include <stdbool.h>
#include "cf_client_rpc.h"
#include "cf_client_signer.h"
#include "dap_chain_common.h"
#include "dap_chain_datum_tx.h"
#include "dap_chain_datum_tx_receipt.h"
#include "dap_chain_net_srv.h"
#include "dap_hash.h"
#include "dap_math_ops.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cf_client_mode {
    CF_CLIENT_MODE_AUTO = 0,
    CF_CLIENT_MODE_FULL_NODE,
    CF_CLIENT_MODE_LITE_RPC
} cf_client_mode_t;

typedef struct cf_client_params {
    cf_client_mode_t mode;
    const char *rpc_host;               /**< NULL = default */
    uint16_t rpc_port;                  /**< 0 = default */
    cf_client_signer_config_t signer;   /**< Signer configuration */
} cf_client_params_t;

int  cf_client_init(const cf_client_params_t *a_params);
void cf_client_deinit(void);
cf_client_mode_t cf_client_get_mode(void);
bool cf_client_is_lite(void);

/* --- Generic blockchain operations -------------------------------------- */

int cf_client_get_balance(const char *a_net_name,
                           const dap_chain_addr_t *a_addr,
                           const char *a_token,
                           uint256_t *a_balance);

int cf_client_create_cond_tx(const char *a_net_name,
                              const char *a_token,
                              uint256_t a_value,
                              dap_chain_net_srv_uid_t a_srv_uid,
                              dap_chain_net_srv_price_unit_uid_t a_unit_type,
                              const void *a_cond_data,
                              size_t a_cond_data_size,
                              dap_chain_hash_fast_t *a_tx_hash_out);

bool cf_client_is_tx_unspent(const char *a_net_name,
                              const dap_chain_hash_fast_t *a_tx_hash);

dap_chain_datum_tx_receipt_t* cf_client_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_receipt, size_t a_size);

int cf_client_set_rpc_endpoint(const char *a_host, uint16_t a_port);

#ifdef __cplusplus
}
#endif

#endif /* CF_CLIENT_H */
