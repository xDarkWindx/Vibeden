# Pedido em aberto ao revisor

1. **Re-revisão do delta de fechamento de P2 (`critical-path-study.md` 10.247, fecha `10.246` sobre `10.245`):**
   - **P2-A:** retirado o skip de `FindBuffer` em `UpdateUniformBuffers` (todo uniforme mantém `binding.buffer_id` vivo e integral); falta no atalho `BindPooledUniform` (inclusive após `MarkWrittenBuffer` → `NoteUniformWrite` num estágio anterior do mesmo draw) cai diretamente no caminho original com `UniformMaybeGpuModified` e `use_fast_buffer`, vinculando o buffer real quando GPU-modificado e alinhado; teste de dois estágios no mesmo draw + métricas `[D]`.
   - **P2-B:** `marks` só para descarte cedo de cópias CPU-CPU; subconjunto estrito provado em E (`SrcCopy`, `Point`, formatos UNORM de aspecto único explícitos, 2D 1:1 dentro dos limites, 1× nativo, faixas virtuais e páginas físicas 4 KiB disjuntas); alias por backing na Thread R (`same_vk_image || backing_overlap`) fechado via snapshot intermediário `CopyImageToBuffer` → `GetTemporaryBuffer` → `CopyBufferToImage` (`TRANSFER_DST_OPTIMAL`); `force-verify` separa blits que já aceleram das cópias em software e compara bytes internos + bordas preservadas contra `sw_blitter`.

- **BW3-B1 (`10.243`, `10.246`)** aprovado para implementação (diff volta ao revisor quando entregue).
- **P0 (`10.244`, `10.246`)** e **GR2 (`10.242`)** liberados para medição no Windows.
- Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.

