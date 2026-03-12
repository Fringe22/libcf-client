# libcf-client — Universal Cellframe RPC Client

Generic JSON-RPC 2.0 client for Cellframe network with pluggable transaction signing.

## Components

| Module | Description |
|--------|-------------|
| `cf_client.h` | High-level facade: init, mode detection (full-node / lite-RPC), balance, cond TX, unspent check |
| `cf_client_rpc.h` | Low-level RPC transport: raw calls, wallet_info, mempool_add, tx_find, srv_order_find |
| `cf_client_signer.h` | Signing abstraction: builtin wallet, external callback, remote node via RPC |

## Modes

- **`CF_CLIENT_MODE_FULL_NODE`** — uses local Cellframe SDK (ledger, mempool, chain)
- **`CF_CLIENT_MODE_LITE_RPC`** — uses public RPC endpoint, SDK only for datum construction
- **`CF_CLIENT_MODE_AUTO`** — auto-detects based on local network availability

## Build

### As part of parent project

```cmake
add_subdirectory(lib/libcf-client)
target_link_libraries(my_target PUBLIC libcf-client)
```

### Standalone

Requires system-installed `dap-sdk-dev`, `cellframe-sdk-dev`, `libjson-c-dev`:

```bash
cd lib/libcf-client
mkdir build && cd build
cmake ..
make
```

## Usage

```c
#include "cf_client.h"

cf_client_params_t params = {
    .mode     = CF_CLIENT_MODE_LITE_RPC,
    .rpc_host = "rpc.cellframe.net",
    .rpc_port = 443,
    .signer.type = CF_CLIENT_SIGNER_BUILTIN,
};
strncpy(params.signer.builtin.wallet_name, "my_wallet", 63);
strncpy(params.signer.builtin.wallets_path, "/opt/wallets", 255);

cf_client_init(&params);

uint256_t balance;
cf_client_get_balance("Backbone", &addr, "CELL", &balance);

cf_client_deinit();
```
