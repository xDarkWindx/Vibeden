# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) e pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** em implementação com o codador (`inbox/coder.md`; relato reservado em `32.88`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** desenho aberto em **`docs/draw-path-plan.md` `32.89`** e enviado ao revisor (`inbox/reviewer.md`):
  - `C3-E4` retirado (verificado no código/log `103726`: `Report3D` já publica e `AcquireGequal` já usa válvula; os `1.052 polls/s` são `OpAcquireEqual`).
  - `LW-2b`: `MutationKind::Cpu` limpa só as palavras tocadas em `entry.covered` (+ `cpu_cleared_since_producer`), sem pular `split.Drain()`.
  - `FM-1`: `MemoryReadView` (16 B, 0 heap) substituindo `std::function` (> SBO) em `FrontRunMacro` + span direto 1-shot em `FrontCallMultiMethod`.
  - `BC-U2`: amplia `uniform_stream_reuse` com `keep`/`keep-verify` (padrão `off`); 90 slots (~4,3 KiB em L1, zero `memcmp`/`ReadBlockUnsafe` no hit) + `RaiseDirtyGenerationRange` nos escritores de motor/cache.
- Próximo passo: receber parecer do revisor sobre `32.89` e a entrega do Bloco Crítico 2 (`32.88`) pelo codador.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.72–32.89, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 2 (2 commits: `RT-M1` e `PD2-WFI`)** · `inbox/coder.md`.
- Para revisor: **Desenho do Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`, `draw-path-plan.md` 32.89)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo `32.88` em `draw-path-plan.md` segue reservado ao relato do Bloco Crítico 2.
