# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) e pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** em implementação com o codador (`inbox/coder.md`; relato reservado em `32.88`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** `LW-2b` **aprovado** (`32.90`); delta **`32.92`** fechando `BC3-B1`..`BC3-B4` e incorporando `BC3-D1`..`BC3-D14` publicado em `docs/draw-path-plan.md` e enviado ao revisor (`inbox/reviewer.md`):
  - `BC3-B1`/`B2` (`FM-1`): `MemoryReadView` deleta rvalues + lambda nomeado nos 4 sítios reais (`maxwell_3d.cpp:1396,1618,1785`, `macro.cpp:1357`); `FrontRunMacro`/`FrontRunOnBack` leem todo uso de `std::span<const u32> params`.
  - `BC3-B3`/`B4` (`BC-U2`): `keep` declarado mitigação relaxada (padrão `off`), `RaiseDirtyGenerationRange` com 1 teste por subida (incl. `texture_cache.h:1355`, `maxwell_dma.cpp:107`), bypass `MissStreakLimit=8`/`BypassBinds=64` sem arena de 2,46 MiB, `keep-verify` por hash em RAM (sem WC), invariantes `D6`/`D8`/`D9`/`D11`, e condições "Pare se" (`provable/s < 25%` ou `verify_mismatches > 0`).
- Próximo passo: receber aprovação do Bloco Crítico 3 (`32.92`) e entrega do Bloco Crítico 2 (`32.88`; Bloco 3 só vai ao codador após `32.88`, `BC3-D14`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.89–32.92, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 2 (2 commits: `RT-M1` e `PD2-WFI`)** · `inbox/coder.md`.
- Para revisor: **Delta do Bloco Crítico 3 (`BC3-B1`..`B4`, `draw-path-plan.md` 32.92)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo `32.88` em `draw-path-plan.md` segue reservado ao relato do Bloco Crítico 2; Bloco 3 só vai ao codador depois de `32.88` (`BC3-D14`).
