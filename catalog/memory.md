# Memory management

### `k_heap.br`
First-fit heap allocator, 8-byte headers, owner tags, block merging.

Depends on: `memmap_esp32c3.br`, `k_types.br`

**Not drop-in as published.** Requires `brx_abi.br`, which is not in this package: it is BRX's own shared-memory ABI, deliberately left out as product-specific. As published, `k_heap.br` does not compile from the flat folder.

### `k_mem.br`
Simple bump/physical memory manager underneath k_heap.

Depends on: `k_types.br`, `memmap_esp32c3.br`
