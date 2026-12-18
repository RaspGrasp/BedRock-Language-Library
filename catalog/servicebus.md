# Service bus pattern

### `svc_types.br`
Stable numeric service IDs + shared message layout.

Depends on: `k_types.br`

### `svc_registry.br`
svc_register(id, handler) + dispatch by ID.

Depends on: `svc_types.br`, `k_types.br`
