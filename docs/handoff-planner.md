# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Codador fechou o Lote 3 (`BC-S1` `c67ef78`) e o núcleo puro de `LW-2` (`b53bc46`, `list_page_copies.h` + testes/mutantes), parando antes da integração (`BufferCache`/Vulkan/`DmaPusher`/`BackStats`) e reportando 2 problemas:
  1. `tools/gpu-written-lists-harness/cache_hooks.cpp` não compila: causa raiz verificada — `extract_hooks.py` extrai `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush)` e `VideoCommon::RenderThread::CacheLockMark` de `vk_rasterizer.cpp:2791-2845` (adicionados em `PD2-E4-B2`/`PD2-E5`), que faltam em `cache_hooks.cpp` / `HookRasterizer`. Enfileirado como commit 1 em `inbox/coder.md` antes da integração de `LW-2`.
  2. Commit `8bc18b28` (`BC-U1-R`) tem assunto de 190 chars: decidido **não** fazer force-push no `dev`; novos `--commits` usam `917b136..HEAD`.
- Despachada em `inbox/reviewer.md` a revisão do diff `48ad1f1..b53bc46` (Lote 3 completo + núcleo puro de `LW-2`), em paralelo com `cache_hooks.cpp` + integração de `LW-2` em `inbox/coder.md`.
- Próximo passo: revisor aprova `48ad1f1..b53bc46`; codador entrega `cache_hooks.cpp` + integração de `LW-2`; depois revisão da integração e 1 rebuild no Windows.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.40–32.44: Lote 3 e `LW-2` passo (a).
- `inbox/reviewer.md` e `inbox/coder.md`: pedidos abertos em paralelo.

## 3. Aguardando validação
`windows-pending.md`: spans do `E` lado a lado nos logs `112520` vs `112720` (sem build); 1 rebuild após Lote 3 + `LW-2`; FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Diff do Lote 3 (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`) + núcleo puro de `LW-2`** (`48ad1f1..b53bc46`) · `inbox/reviewer.md`.
- Para codador: **Conserto de `gpu-written-lists-harness/cache_hooks.cpp` + integração de `LW-2` passo (a)** · `inbox/coder.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
