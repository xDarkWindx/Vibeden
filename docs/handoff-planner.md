# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** desenho **100% aprovado** (`32.73`, `32.82`, `666d4d1`, 0 `[B]`); na fila do codador logo após fechar o delta do Bloco Crítico 1.
- **Bloco Crítico 1:** entregue (`32.69`, `c204388..cd3d735`) e revisado (`32.83`, `81d1568`): `BC1-0` e `PD2-SYNC-DIRTY` conferidos; **2 `[B]`** (`BC1-B4`, `BC1-B5`) e **2 `[D]`** (`BC1-D11`, `BC1-D12`) despachados como delta (2 commits) em `docs/inbox/coder.md`:
  - `BC1-B4`: `MarkedRangeCache` troca `const void*` por `memory_manager.GetID()` (`std::uint64_t`) para impedir hit após reciclagem de endereço com geração 1.
  - `BC1-B5`: `RenderThread::fatal_halt` + `ThrowIfFatalHalt()` em `PlayCarried`/`Channel::Loop` (para pacotes seguintes sem deadlock), `DrainCarriedOnEngine`, `WaitRenderAtFrontDrain` e os 3 ramos de `WaitListCut` (já preparando a base de `BC2-B5` de `32.81`).
  - `BC1-D11`/`D12`: separar `front_waiting` (`WaitForSpace`) de `front_waiting_drain`, contar pacotes `CarriedOnly` por motivo, `has_pending_carried` só na transição `0 → 1`, sem duplo `++view_epoch` no `default:` de `CallMultiMethod`.
- Próximo passo: receber entrega do delta do Bloco Crítico 1 (`32.84`), enviar ao revisor para fechar CB1, e em seguida despachar o Bloco Crítico 2 (`RT-M1` + `PD2-WFI`) ao codador.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.69, 32.81–32.83 e `inbox/coder.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: A/B do Bloco Crítico 1 na sacada assim que `BC1-B4`/`B5` fecharem; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Delta do Bloco Crítico 1 (2 commits: `BC1-B4` e `BC1-B5`/`BC1-D11`/`BC1-D12`)** · `inbox/coder.md`.
- Para revisor: nenhuma (aguarda entrega do delta do Bloco Crítico 1).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico; A/B separa Bloco 1 (antes vs Bloco 1) e depois Bloco 1 vs Blocos 1+2.
