/**
 * @file cf_client_signer.h
 * @brief Pluggable transaction/receipt signing abstraction
 *
 * Three backends:
 * 1. CF_CLIENT_SIGNER_BUILTIN      — local SDK wallet files
 * 2. CF_CLIENT_SIGNER_EXTERNAL     — user-provided callbacks
 * 3. CF_CLIENT_SIGNER_REMOTE_NODE  — delegates to a remote node via RPC
 *
 * @copyright (c) 2025-2026 Cellframe Network
 */

#ifndef CF_CLIENT_SIGNER_H
#define CF_CLIENT_SIGNER_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "dap_chain_common.h"
#include "dap_chain_datum_tx.h"
#include "dap_chain_datum_tx_receipt.h"
#include "dap_enc_key.h"
#include "dap_hash.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cf_client_signer_type {
    CF_CLIENT_SIGNER_BUILTIN = 0,
    CF_CLIENT_SIGNER_EXTERNAL,
    CF_CLIENT_SIGNER_REMOTE_NODE,
    CF_CLIENT_SIGNER_DELEGATED       /**< Delegated key: externally generated enc_key for receipt signing */
} cf_client_signer_type_t;

typedef int (*cf_client_sign_tx_cb_t)(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                                       dap_chain_datum_tx_t **a_out, size_t *a_out_size,
                                       void *a_user_data);

typedef dap_chain_datum_tx_receipt_t* (*cf_client_sign_receipt_cb_t)(
    dap_chain_datum_tx_receipt_t *a_receipt, size_t a_size, void *a_user_data);

typedef int (*cf_client_sign_raw_cb_t)(const void *a_data, size_t a_size,
                                        void **a_sign_out, size_t *a_sign_size,
                                        void *a_user_data);

typedef struct cf_client_signer_config {
    cf_client_signer_type_t type;
    union {
        struct {
            char wallet_name[64];
            char wallets_path[256];
        } builtin;
        struct {
            cf_client_sign_tx_cb_t      sign_tx;
            cf_client_sign_receipt_cb_t sign_receipt;
            cf_client_sign_raw_cb_t    sign_raw;
            void *user_data;
        } external;
        struct {
            char rpc_host[256];
            uint16_t rpc_port;
            char wallet_name[64];
        } remote_node;
    };
} cf_client_signer_config_t;

/**
 * @brief Set delegated key for receipt/tx signing
 * @param a_key Encryption key (ownership NOT transferred, caller manages lifecycle)
 * @return 0 on success
 */
int cf_client_signer_set_delegated_key(dap_enc_key_t *a_key);

int  cf_client_signer_init(const cf_client_signer_config_t *a_config);
void cf_client_signer_deinit(void);
int  cf_client_signer_set_config(const cf_client_signer_config_t *a_config);
cf_client_signer_type_t cf_client_signer_get_type(void);

int cf_client_signer_sign_tx(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                              dap_chain_datum_tx_t **a_out, size_t *a_out_size);

dap_chain_datum_tx_receipt_t* cf_client_signer_sign_receipt(
    dap_chain_datum_tx_receipt_t *a_receipt, size_t a_size);

int cf_client_signer_get_pkey_hash(dap_hash_fast_t *a_pkey_hash);
int cf_client_signer_get_addr(dap_chain_net_id_t a_net_id, dap_chain_addr_t *a_out);

#ifdef __cplusplus
}
#endif

#endif /* CF_CLIENT_SIGNER_H */
