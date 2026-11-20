# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: `PD2-E5-S1` e `H1` aprovados (`32.19`); acordo `ConversaDefinitiva.md` (Rodadas 1–4) fechado e desenho técnico do **Lote 1** (`draw-path-plan.md` 32.20: `C3-E1` `AcquireEqual` + válvula de poll, `C3-E2` inline QMD `0x107` em `ReleaseNotes` no Front fechando `C3-B1`/`C3-B2`, `PD2-E5-M1` `macro_query_reads=exact|stale` + `MarkRenderTarget`, `PD2-E5-B5` `FragmentBarrier` postado, `PD2-E5-D1` tempo dormido por site + contador `OCCL_LEAN`) enfileirado em `docs/inbox/reviewer.md`.
- Próximo passo: receber parecer de `32.20` do revisor, liberar o Lote 1 inteiro ao codador (5 commits), e só então pedir 1 build Windows medindo o Lote 1 completo (base + combo + `acquire_answer=verify` + diagnósticos que decidem o Bloco 3).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.20: desenho fechado do Lote 1 (5 itens).
- `ConversaDefinitiva.md`: linha do tempo medida de E (`382d561`), Rodada 4 (drains de acquire/QMD) e critério de pronto do Lote 1.
- `inbox/reviewer.md`: pedido de revisão de desenho do Lote 1 (`32.20`).

## 3. Aguardando validação
`windows-pending.md`: Fritchii v6.2 sem patches de título (referência de teto); build do Lote 1 assim que entregue; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: caixa vazia (`inbox/coder.md`; aguarda aprovação de `32.20`).
- Para revisor: desenho `32.20` do Lote 1 (`C3-E1`, `C3-E2`, `M1`, `B5`, `D1`) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
