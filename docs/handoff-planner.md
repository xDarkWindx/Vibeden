# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: `Lote1-B1` (`46b9b80d`) entregue e validado no Windows (`poll_equal_waits 0/s`, sem travar); consenso fechado com Auditor e Revisor (`ConversaDefinitiva.md` Rodadas 5–12): gargalo é CPU em `E` (`35,3 ms` base; `R` já faz `15,0 ms` e `Front` `17,0 ms`, iguais ao Fritchii v6.2). Plugagem 3D de `C3-E3` pausada.
- Fechado **desenho `32.30` — Lote 2 (`BC-U1`, `BC-G1`, `PD2-E5-I1`)** e enviado ao revisor (`inbox/reviewer.md`), junto com o diff `46b9b80d..af5076fb`.
- Próximo passo: parecer do revisor sobre `32.30` → implementação pelo codador → 1 rebuild Windows; em paralelo, usuário pode rodar no `46b9b80d` já compilado o combo com `M1+B5` (`macro_query_reads=stale`) e o teste SMT (`base + pin`), que decidem o Lote 3 (`OCCL_LEAN` etc.).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.30: desenho fechado do Lote 2 (`BC-U1`, `BC-G1`, `PD2-E5-I1`) e porta do Lote 3.
- `ConversaDefinitiva.md` Rodadas 10–12: acordo completo entre Auditor, Revisor e Planejador.

## 3. Aguardando validação
`windows-pending.md`: no `46b9b80d` já compilado: combo `M1+B5` (sem/com stats, lê `occl-lean candidates/s`), base `pin`, opcional Fritchii `ONEF=0`; depois 1 rebuild com o Lote 2 (`32.30`); FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: caixa vazia (`C3-E3` 3D pausado) · `inbox/coder.md`.
- Para revisor: desenho **`32.30`** (Lote 2) + diff `46b9b80d..af5076fb` · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
