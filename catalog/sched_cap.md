# Scheduling & capabilities

### `k_sched.br`
Round-robin scheduler, fixed time slices.

Depends on: `k_types.br`, `k_mem.br`, `memmap_esp32c3.br`, `port_timer.br`, `port_cpu.br`

### `k_cap.br`
Flat parallel-array capability table (type/rights/object/badge).

Depends on: `k_types.br`, `memmap_esp32c3.br`
