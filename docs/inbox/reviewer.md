# Pedido em aberto ao revisor

**E1-A-B2, passos 1 e 2 de 10.14, revisão do diff** (contrato; `3ce75de1..c7e5859c`, relato em
`critical-path-study.md` 10.15). `ServerManager::Stop` e `KernelCore::StopServiceThreads` na Fase 1 (juntam as threads
de serviço mantendo sessões; servidor tardio recusado e contado), `Conductor::Stop` junta o `VSyncThread` com a GPU
viva. Pré-revisão do planejador: a recusa em `RunServer` durante o desligamento do kernel já existia e agora é contada
e não prende o destrutor; a ordem do B3 se mantém (`terminal_suspend` antes de `CancelWaits`, ambos antes do
`suspend_guard`). O passo 3 entrou depois, abaixo.

**E1-A-B2 passo 3 (10.16), revisão do diff** (contrato; `7d422cfc..38b4b3c8`, relato em 10.17). Áudio parado na Fase
1 sem destruir sessões; sessões e `audio_core` destruídos depois da Fase 4. Pré-revisão do planejador: as quatro
conferências do pedido (threads de áudio, threads vivas das fases 2 a 4, destrutores depois da Fase 4, ordem de
travas) voltaram positivas e com arquivo e linha; desvios aceitos: término permanente (`TerminateLatch`), porque o
evento original zera sozinho e uma segunda espera travaria; `Remove` usa `StopThreadsUnsafe` para não travar em
`mutex2`. Com isso E1-A-B2 fica completo para o parecer.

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
