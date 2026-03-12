/**
 * @file test_cf_client_rpc.c
 * @brief Unit tests for cf_client_rpc module
 *
 * Tests:
 *  - Init/deinit lifecycle
 *  - Default endpoint values
 *  - Custom endpoint values
 *  - Endpoint change at runtime
 *  - Timeout configuration
 *  - Idempotent init (double-init)
 *  - Argument validation (NULL guards)
 *  - Operations on uninitialized client
 */

#include "dap_test.h"
#include "cf_client_rpc.h"
#include "dap_common.h"

/* ========================================================================
 * Init / Deinit lifecycle
 * ====================================================================== */

static void test_rpc_init_defaults(void)
{
    dap_assert(cf_client_rpc_is_initialized() == false,
               "RPC not initialized before init");

    int rc = cf_client_rpc_init(NULL, 0);
    dap_assert(rc == 0, "RPC init with NULL host and 0 port succeeds");
    dap_assert(cf_client_rpc_is_initialized() == true,
               "RPC is initialized after init");

    char host[256] = {0};
    uint16_t port = 0;
    cf_client_rpc_get_endpoint(host, sizeof(host), &port);
    dap_assert_str_equal(host, CF_CLIENT_RPC_DEFAULT_HOST,
                         "Default host is rpc.cellframe.net");
    dap_assert(port == CF_CLIENT_RPC_DEFAULT_PORT,
               "Default port is 443");

    cf_client_rpc_deinit();
    dap_assert(cf_client_rpc_is_initialized() == false,
               "RPC not initialized after deinit");
}

static void test_rpc_init_custom(void)
{
    int rc = cf_client_rpc_init("my.rpc.host", 8080);
    dap_assert(rc == 0, "RPC init with custom host/port succeeds");

    char host[256] = {0};
    uint16_t port = 0;
    cf_client_rpc_get_endpoint(host, sizeof(host), &port);
    dap_assert_str_equal(host, "my.rpc.host", "Custom host stored");
    dap_assert(port == 8080, "Custom port stored");

    cf_client_rpc_deinit();
}

static void test_rpc_double_init(void)
{
    int rc1 = cf_client_rpc_init("host1", 1111);
    dap_assert(rc1 == 0, "First init succeeds");

    int rc2 = cf_client_rpc_init("host2", 2222);
    dap_assert(rc2 == 0, "Second init returns 0 (idempotent)");

    char host[256] = {0};
    uint16_t port = 0;
    cf_client_rpc_get_endpoint(host, sizeof(host), &port);
    dap_assert_str_equal(host, "host1",
                         "Double init keeps first endpoint (idempotent)");
    dap_assert(port == 1111, "Double init keeps first port");

    cf_client_rpc_deinit();
}

static void test_rpc_double_deinit(void)
{
    cf_client_rpc_init("host", 443);
    cf_client_rpc_deinit();
    cf_client_rpc_deinit();
    dap_pass_msg("Double deinit doesn't crash");
}

/* ========================================================================
 * Endpoint management
 * ====================================================================== */

static void test_rpc_set_endpoint(void)
{
    cf_client_rpc_init(NULL, 0);

    int rc = cf_client_rpc_set_endpoint("new.host.net", 9090);
    dap_assert(rc == 0, "set_endpoint succeeds");

    char host[256] = {0};
    uint16_t port = 0;
    cf_client_rpc_get_endpoint(host, sizeof(host), &port);
    dap_assert_str_equal(host, "new.host.net", "Endpoint host updated");
    dap_assert(port == 9090, "Endpoint port updated");

    cf_client_rpc_deinit();
}

static void test_rpc_set_endpoint_null_host(void)
{
    cf_client_rpc_init(NULL, 0);

    int rc = cf_client_rpc_set_endpoint(NULL, 1234);
    dap_assert(rc != 0, "set_endpoint with NULL host fails");

    rc = cf_client_rpc_set_endpoint("", 1234);
    dap_assert(rc != 0, "set_endpoint with empty host fails");

    char host[256] = {0};
    uint16_t port = 0;
    cf_client_rpc_get_endpoint(host, sizeof(host), &port);
    dap_assert_str_equal(host, CF_CLIENT_RPC_DEFAULT_HOST,
                         "Host unchanged after invalid set");

    cf_client_rpc_deinit();
}

static void test_rpc_set_endpoint_port_zero(void)
{
    cf_client_rpc_init("original.host", 7777);

    cf_client_rpc_set_endpoint("changed.host", 0);

    char host[256] = {0};
    uint16_t port = 0;
    cf_client_rpc_get_endpoint(host, sizeof(host), &port);
    dap_assert_str_equal(host, "changed.host", "Host updated");
    dap_assert(port == 7777, "Port unchanged when 0 passed");

    cf_client_rpc_deinit();
}

/* ========================================================================
 * Timeout
 * ====================================================================== */

static void test_rpc_set_timeout(void)
{
    cf_client_rpc_init(NULL, 0);

    cf_client_rpc_set_timeout(5000);
    dap_pass_msg("set_timeout(5000) doesn't crash");

    cf_client_rpc_set_timeout(0);
    dap_pass_msg("set_timeout(0) resets to default");

    cf_client_rpc_deinit();
}

/* ========================================================================
 * Argument validation on uninitialized client
 * ====================================================================== */

static void test_rpc_calls_before_init(void)
{
    dap_assert(cf_client_rpc_is_initialized() == false,
               "Not initialized before test");

    dap_chain_addr_t dummy_addr = {0};
    uint256_t balance = {0};
    int rc = cf_client_rpc_get_balance("net", &dummy_addr, "CELL", &balance);
    dap_assert(rc != 0, "get_balance fails when not initialized");

    dap_chain_hash_fast_t hash = {0};
    bool unspent = true;
    rc = cf_client_rpc_tx_check_unspent("net", &hash, &unspent);
    dap_assert(rc != 0, "tx_check_unspent fails when not initialized");

    char *resp = NULL;
    rc = cf_client_rpc_call_raw("method", NULL, &resp);
    dap_assert(rc != 0, "call_raw fails when not initialized");
    dap_assert(resp == NULL, "call_raw output is NULL on failure");

    rc = cf_client_rpc_srv_order_find("net", "sell", "0x1", NULL, &resp);
    dap_assert(rc != 0, "srv_order_find fails when not initialized");
}

/* ========================================================================
 * NULL argument guards (initialized client)
 * ====================================================================== */

static void test_rpc_null_args(void)
{
    cf_client_rpc_init(NULL, 0);

    uint256_t balance = {0};
    int rc = cf_client_rpc_get_balance(NULL, NULL, NULL, NULL);
    dap_assert(rc != 0, "get_balance(NULL, NULL, NULL, NULL) fails");

    dap_chain_addr_t addr = {0};
    rc = cf_client_rpc_get_balance("net", &addr, "CELL", NULL);
    dap_assert(rc != 0, "get_balance with NULL balance output fails");

    rc = cf_client_rpc_mempool_add(NULL, NULL, NULL, 0, NULL);
    dap_assert(rc != 0, "mempool_add all-NULL fails");

    rc = cf_client_rpc_call_raw(NULL, NULL, NULL);
    dap_assert(rc != 0, "call_raw(NULL, NULL, NULL) fails");

    rc = cf_client_rpc_srv_order_find(NULL, NULL, NULL, NULL, NULL);
    dap_assert(rc != 0, "srv_order_find all-NULL fails");

    cf_client_rpc_deinit();
}

/* ========================================================================
 * get_endpoint edge cases
 * ====================================================================== */

static void test_rpc_get_endpoint_null_bufs(void)
{
    cf_client_rpc_init(NULL, 0);

    cf_client_rpc_get_endpoint(NULL, 0, NULL);
    dap_pass_msg("get_endpoint(NULL, 0, NULL) doesn't crash");

    uint16_t port = 0;
    cf_client_rpc_get_endpoint(NULL, 0, &port);
    dap_assert(port == CF_CLIENT_RPC_DEFAULT_PORT,
               "get_endpoint with NULL buf still returns port");

    cf_client_rpc_deinit();
}

/* ========================================================================
 * Main
 * ====================================================================== */

int main(void)
{
    dap_print_module_name("cf_client_rpc");

    test_rpc_init_defaults();
    test_rpc_init_custom();
    test_rpc_double_init();
    test_rpc_double_deinit();
    test_rpc_set_endpoint();
    test_rpc_set_endpoint_null_host();
    test_rpc_set_endpoint_port_zero();
    test_rpc_set_timeout();
    test_rpc_calls_before_init();
    test_rpc_null_args();
    test_rpc_get_endpoint_null_bufs();

    printf("\n\t%sAll cf_client_rpc tests passed!%s\n\n",
           TEXT_COLOR_GRN, TEXT_COLOR_RESET);
    return 0;
}
