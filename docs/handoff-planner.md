# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) → pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** em implementação com o codador (`inbox/coder.md`; relato reservado em `32.88`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** desenho **100% aprovado** (`2250ff3`, `32.95`, incluir `BC3-D17` no despacho pós-`32.88`).
- **Bloco Crítico 4 (`QC-1` + `TC-M1`):** desenho aberto em **`docs/draw-path-plan.md` `32.96`** e enviado ao revisor (`inbox/reviewer.md`):
  - `QC-1`: `ReportOperation` de 48 B (`<= 48 B` SBO MSVC, `impl->streamers` imutável, construção pós-retorno `Payload`) + `FenceManager::OperationList = std::vector` com pool reciclado `spare_operations` (sem travas extras).
  - `TC-M1`: corrige `cacheable` falso quando `source.size < count * stride`, `HandleTableCache<4>` in-place preservando `descriptor_cache` para `PatchCompactElements`, `PrepareTableLayout`/`DecodeTableElementsFromBytes` içado, `SlotMemo` 8 B em L1d (`25 KiB` vs `91 KiB`).
  - `PD2-COMPUTE` deixado fora até o A/B dos Blocos 1–3 confirmar se `E` segue mais lento que `R`.
- Próximo passo: receber parecer do revisor sobre `32.96` e entrega do Bloco Crítico 2 (`32.88`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.89–32.96, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 2 (2 commits: `RT-M1` e `PD2-WFI`)** · `inbox/coder.md` (Bloco 3 aprovado na fila após `32.88`; Bloco 4 após Bloco 3).
- Para revisor: **Desenho do Bloco Crítico 4 (`QC-1` + `TC-M1`, `draw-path-plan.md` 32.96)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo `32.88` em `draw-path-plan.md` segue reservado ao relato do Bloco Crítico 2; ao despachar Bloco 3, incluir `BC3-D17`.
