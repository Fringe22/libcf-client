/**
 * @file test_cf_client_external_signer.c
 * @brief Integration test: full external signer lifecycle
 *
 * Validates the complete flow:
 *  1. Init signer with external callbacks
 *  2. Sign TX → verify signature added, call tracked
 *  3. Sign receipt → verify signature added, call tracked
 *  4. Reconfigure to different external callbacks
 *  5. Sign again → new callback invoked, old one not
 *  6. Multiple rapid sign cycles (stress)
 *  7. Deinit
 *
 * Uses dap_mock framework for call tracking.
 */

#include "dap_test.h"
#include "dap_mock.h"
#include "cf_client_signer.h"
#include "dap_common.h"

#include <string.h>
#include <stdlib.h>

/* ========================================================================
 * External callback set A — appends 0xAA
 * ====================================================================== */

static dap_mock_function_state_t *s_mock_tx_a = NULL;
static dap_mock_function_state_t *s_mock_receipt_a = NULL;

static int s_sign_tx_a(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                        dap_chain_datum_tx_t **a_out, size_t *a_out_size,
                        void *a_user_data)
{
    void *args[] = {(void*)a_tx, (void*)(intptr_t)a_size, a_out, a_out_size, a_user_data};
    dap_mock_record_call(s_mock_tx_a, args, 5, NULL);

    size_t out_sz = a_size + 1;
    *a_out = (dap_chain_datum_tx_t*)calloc(1, out_sz);
    memcpy(*a_out, a_tx, a_size);
    ((uint8_t*)*a_out)[a_size] = 0xAA;
    *a_out_size = out_sz;
    return 0;
}

static dap_chain_datum_tx_receipt_t* s_sign_receipt_a(
    dap_chain_datum_tx_receipt_t *a_r, size_t a_size, void *a_user_data)
{
    void *args[] = {a_r, (void*)(intptr_t)a_size, a_user_data};
    dap_mock_record_call(s_mock_receipt_a, args, 3, NULL);

    size_t out_sz = a_size + 1;
    dap_chain_datum_tx_receipt_t *out = calloc(1, out_sz);
    memcpy(out, a_r, a_size);
    ((uint8_t*)out)[a_size] = 0xAA;
    return out;
}

/* ========================================================================
 * External callback set B — appends 0xBB
 * ====================================================================== */

static dap_mock_function_state_t *s_mock_tx_b = NULL;

static int s_sign_tx_b(const dap_chain_datum_tx_t *a_tx, size_t a_size,
                        dap_chain_datum_tx_t **a_out, size_t *a_out_size,
                        void *a_user_data)
{
    void *args[] = {(void*)a_tx, (void*)(intptr_t)a_size, a_out, a_out_size, a_user_data};
    dap_mock_record_call(s_mock_tx_b, args, 5, NULL);

    size_t out_sz = a_size + 1;
    *a_out = (dap_chain_datum_tx_t*)calloc(1, out_sz);
    memcpy(*a_out, a_tx, a_size);
    ((uint8_t*)*a_out)[a_size] = 0xBB;
    *a_out_size = out_sz;
    return 0;
}

/* ========================================================================
 * Integration test: full lifecycle
 * ====================================================================== */

static void test_full_external_signer_lifecycle(void)
{
    dap_mock_init();
    s_mock_tx_a      = dap_mock_register("sign_tx_a");
    s_mock_receipt_a  = dap_mock_register("sign_receipt_a");
    s_mock_tx_b      = dap_mock_register("sign_tx_b");

    /* Step 1: Init with callback set A */
    int tag_a = 0xA;
    cf_client_signer_config_t cfg_a = {0};
    cfg_a.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg_a.external.sign_tx = s_sign_tx_a;
    cfg_a.external.sign_receipt = s_sign_receipt_a;
    cfg_a.external.user_data = &tag_a;

    int rc = cf_client_signer_init(&cfg_a);
    dap_assert(rc == 0, "[step1] Init with callback set A");

    /* Step 2: Sign TX with set A */
    dap_chain_datum_tx_t tx = {0};
    tx.header.ts_created = 100;
    dap_chain_datum_tx_t *signed_tx = NULL;
    size_t signed_sz = 0;

    rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &signed_tx, &signed_sz);
    dap_assert(rc == 0, "[step2] sign_tx with set A succeeds");
    dap_assert(dap_mock_get_call_count(s_mock_tx_a) == 1,
               "[step2] set A tx callback called once");
    dap_assert(((uint8_t*)signed_tx)[sizeof(tx)] == 0xAA,
               "[step2] set A signature byte 0xAA");
    free(signed_tx);

    /* Step 3: Sign receipt with set A */
    uint8_t rbuf[32] = {0};
    memset(rbuf, 0x11, sizeof(rbuf));
    dap_chain_datum_tx_receipt_t *signed_r =
        cf_client_signer_sign_receipt((dap_chain_datum_tx_receipt_t*)rbuf, sizeof(rbuf));
    dap_assert(signed_r != NULL, "[step3] sign_receipt with set A succeeds");
    dap_assert(dap_mock_get_call_count(s_mock_receipt_a) == 1,
               "[step3] set A receipt callback called once");
    dap_assert(((uint8_t*)signed_r)[sizeof(rbuf)] == 0xAA,
               "[step3] set A receipt signature byte 0xAA");
    free(signed_r);

    /* Step 4: Reconfigure to callback set B */
    int tag_b = 0xB;
    cf_client_signer_config_t cfg_b = {0};
    cfg_b.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg_b.external.sign_tx = s_sign_tx_b;
    cfg_b.external.user_data = &tag_b;

    rc = cf_client_signer_set_config(&cfg_b);
    dap_assert(rc == 0, "[step4] Reconfig to set B succeeds");

    /* Step 5: Sign TX with set B */
    signed_tx = NULL; signed_sz = 0;
    rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &signed_tx, &signed_sz);
    dap_assert(rc == 0, "[step5] sign_tx with set B succeeds");
    dap_assert(dap_mock_get_call_count(s_mock_tx_b) == 1,
               "[step5] set B tx callback called once");
    dap_assert(dap_mock_get_call_count(s_mock_tx_a) == 1,
               "[step5] set A tx callback still only 1 (not re-invoked)");
    dap_assert(((uint8_t*)signed_tx)[sizeof(tx)] == 0xBB,
               "[step5] set B signature byte 0xBB");

    /* Verify user_data from set B */
    dap_mock_call_record_t *last = dap_mock_get_last_call(s_mock_tx_b);
    dap_assert(last != NULL && last->args[4] == &tag_b,
               "[step5] set B user_data is &tag_b");
    free(signed_tx);

    /* Step 6: Rapid sign cycles (stress) */
    dap_mock_reset(s_mock_tx_b);
    int stress_count = 50;
    for (int i = 0; i < stress_count; i++) {
        signed_tx = NULL; signed_sz = 0;
        tx.header.ts_created = (uint32_t)i;
        rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &signed_tx, &signed_sz);
        dap_assert_PIF(rc == 0, "Stress sign_tx iteration");
        dap_assert_PIF(signed_tx != NULL, "Stress sign_tx output");
        free(signed_tx);
    }
    dap_assert(dap_mock_get_call_count(s_mock_tx_b) == stress_count,
               "[step6] Stress: all 50 calls tracked");

    /* Step 7: Deinit */
    cf_client_signer_deinit();
    dap_pass_msg("[step7] Deinit after full lifecycle");

    dap_mock_deinit();
}

/* ========================================================================
 * Integration test: init → sign → deinit → re-init → sign (clean state)
 * ====================================================================== */

static void test_reinit_clean_state(void)
{
    dap_mock_init();
    s_mock_tx_a = dap_mock_register("reinit_tx_a");

    cf_client_signer_config_t cfg = {0};
    cfg.type = CF_CLIENT_SIGNER_EXTERNAL;
    cfg.external.sign_tx = s_sign_tx_a;
    cf_client_signer_init(&cfg);

    dap_chain_datum_tx_t tx = {0};
    dap_chain_datum_tx_t *out = NULL;
    size_t out_sz = 0;

    cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    free(out);
    dap_assert(dap_mock_get_call_count(s_mock_tx_a) == 1, "[reinit] 1 call before deinit");

    cf_client_signer_deinit();

    /* Operations must fail after deinit */
    out = NULL; out_sz = 0;
    int rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    dap_assert(rc != 0, "[reinit] sign_tx fails after deinit");

    /* Re-init: counter continues (same mock object), but that's expected */
    cf_client_signer_init(&cfg);
    out = NULL; out_sz = 0;
    rc = cf_client_signer_sign_tx(&tx, sizeof(tx), &out, &out_sz);
    dap_assert(rc == 0, "[reinit] sign_tx works after re-init");
    free(out);
    dap_assert(dap_mock_get_call_count(s_mock_tx_a) == 2, "[reinit] 2 calls total");

    cf_client_signer_deinit();
    dap_mock_deinit();
}

/* ========================================================================
 * Main
 * ====================================================================== */

int main(void)
{
    dap_print_module_name("cf_client integration: external signer");

    test_full_external_signer_lifecycle();
    test_reinit_clean_state();

    printf("\n\t%sAll cf_client external signer integration tests passed!%s\n\n",
           TEXT_COLOR_GRN, TEXT_COLOR_RESET);
    return 0;
}
