# Pedido em aberto ao revisor

1. **Re-revisão do delta de fechamento de P2-B (`critical-path-study.md` 10.249, fecha `10.248`):** nenhuma cópia de software é promovida (todas permanecem síncronas em `CatchUp`, preservando RAM/`BufferCache` para DMA linear); `posted_blit=proven-verify|proven` (padrão `on`) usa `marks` só como filtro barato inicial e prova em E (`PostedGpuTargetTable` 32 entradas, `num_samples == 1`, `levels == 1`, base `{0,0}` exata + `TextureCacheBase::gpu_modified_revoke_epoch` incrementado na entrada e saída de `DownloadMemory`, `PrepareImage(invalidate)`, `DeleteImage` e `Remapped` + evicção por sobreposição em E e limpeza em `TickFrame`/flushes/troca de canal) que `src` ou `dst` já é alvo `GpuModified` vivo na ordem do fluxo; `proven-verify` valida `proven_disagree == 0` e mede a parcela capturada dos blits já acelerados e motivos de recusa.

- **P2-A (`10.247`, `10.248`)** e **BW3-B1 (`10.243`, `10.246`)** aprovados para implementação (diffs voltam ao revisor quando entregues).
- **P0 (`10.244`, `10.246`)** e **GR2 (`10.242`)** liberados para medição no Windows.
- Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.

