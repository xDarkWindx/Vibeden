# Pedido em aberto ao revisor

Diff do Lote A (A1..A6, `db6007d..153f33f`, relato `architecture-plan.md` 14.6; desenho fechado em 14.4/14.5). Pontos para
olhar: `Sampler` (`vk_texture_cache.cpp`: dtor, spare, `GiveBack`), `CreateGuestBuffer` (`vk_buffer_cache.cpp`),
`ReleaseIdleBuffers` e `CreateAlignedBuffer`, a parte `_WIN32` de `memory_detect.cpp`. Só [B] volta, como delta.
