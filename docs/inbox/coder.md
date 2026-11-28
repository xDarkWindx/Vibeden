# Pedido em aberto ao codador

1. **Limpeza de 10.72** (mecânica): `critical-path-study.md` 10.73, item "Limpeza". Em curso.
2. **Lote 1 do porte das pontas novas** — **em espera** (usuário, 2026-11-28): consolidar com o levantamento de outro
   agente antes de codar; a lista abaixo é a do `perf-ledger.md` 6.3 e pode mudar. Depois do item 1 (os dois tocam `vk_rasterizer.cpp`). Um commit por item, cada experimento atrás de `getenv`,
   desligado por padrão, uma linha de log quando ligado; só `msvc-check` e os harnesses existentes; sem política, sem
   harness ou mutante novo, sem docs além de uma linha em `windows-pending.md` com as chaves:
   - `EDEN_DEFER_UNTRACK=1`: o `-1` do rastreio de páginas aplicado depois de soltar `buffer_cache.mutex` no
     `OnCPUWrite`, e o `Unmap` esperando os pendentes (`xLichx` `2dad3dbe`, `DeferredPageCaching`).
   - `EDEN_IDLE_SUBMIT=1`: `FlushWork` submete o gravado quando a GPU está ociosa há mais de 100 µs, sem render pass
     aberto nem clear adiado, e não com pacote da render pendente (`xLichx` `489f2f87`, `IdleGpuAwaitsWork`).
   - `EDEN_TOUCH_ONCE=1`: o nó LRU do buffer tocado uma vez por quadro por slot (`xLichx` `de919f34` parte 2).
   - Sem chave (exato, mecânico): `BufferCacheRuntime::CurrentTick` inline (`xLichx` `797a9b5f`).
   - Robustez (exata, mecânica, um commit cada): `current_unswizzle_frame` inicializado; `TryFindBase` sem `.value()`
     que lança; `ASSERT` de tamanho em `util.cpp` vira o mínimo; segmento esparso sem `cpu_addr` pulado com aviso
     contado; log de leitura e escrita em memória não mapeada com orçamento e contador (`91d9de62`, `bce7acdb`,
     `8b84a70d`, `4a558454`, `528dae4b`).
