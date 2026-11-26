# Pedido em aberto ao revisor

**Delta de E1 Parte A para 10.12, revisão do diff** (contrato; `1c5f4793..c19df4b3`, relato em
`critical-path-study.md` 10.13). Fecha E1-A-B1 (barreira `FlushHostActions` no `~nvhost_ctrl` e no clear em
`Signalling`), E1-A-B3 (`terminal_suspend` em vez de `IsShuttingDown`, que a interface liga antes de o jogo sair; trava
só em volta do `SuspendEmulation(true)`; o cancelamento já era permanente) e E1-A-B4 (`front_queue` no resumo).
Pré-revisão do planejador: ordem de travas sem mudança (eventos → `guard`), e a ação em voo não toma a trava dos
eventos. **E1-A-B2 continua aberto:** o movimento dos resets não fecha (o `nvdrv:gsv` morre no `CloseServices`, e
o `VSyncThread` do vi passaria a empurrar comando para a thread da GPU já parada); volta ao desenho (Neon).

Sem diff pronto para revisão nesta caixa (2026-11-26).

- **E1 Parte A:** diff bloqueado por E1-A-B1 a E1-A-B4. Próxima passagem após o delta do encerramento
  (`critical-path-study.md` 10.12).
- **`diag_ceiling` e E1 Parte B:** diffs aprovados sobre `86a844fb` (`critical-path-study.md` 10.10 e 10.11).
- **DS-1:** revisado em `f88febe` (`debug-server.md` §5).
