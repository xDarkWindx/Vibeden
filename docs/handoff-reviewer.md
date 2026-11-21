# Handoff: revisor

Atualizado em 2026-11-21 sobre `e9b1349d`.

## 1. Agora

- **Delta do Lote 4 revisado (32.54, rodada única):** `L4-0`/`L4-1` **aprovados**, item 2 do codador liberado. Resta 1 [B], `AUD-B1-B1`: o teste que 32.53 manda para o `AUD-B1` não tem harness (nenhum compila `buffer_cache.h`), e o commit A do item 1 já está liberado — ele precisa do delta curto antes de entrar. 4 [D] (`L4-D10`..`L4-D13`), sendo a mais útil a quinta causa `other` no contador de selos.
- **Auditoria de rotina do código de ontem (32.52, a pedido do usuário):** 1 [B] `AUD-B1` (BC-G1: o memo de binding perde o `SynchronizeBufferWrites` dos fences `Accurate`, invisível ao `verify`; está no `dev` com padrão `on`) e 7 [D]. Precisa de dono: é código já aprovado, então o planejador abre item (ou manda o delta ao codador) e decide a ordem. `AUD-D1` vale antes de postar compute ou mesh.
- Parecer do desenho do Lote 4 (32.50, **2ª leitura**; a 1ª foi ao registro): **bloqueado por `L4-B1`, `L4-B2`, `L4-B3`**, 9 [D]. O que mais importa: `L4-B3` (o desenho reverte a invariante de 32.7 — nenhum selo no R — e a prova que cita está no `Drain`, não no `Checkpoint`) e `L4-D1` (o contrato de `B4'` já não se sustenta: selo duplo do `PrepareCounter` superestima `packets` em 2; sem caso em jogo). Falta o fechamento do delta; `inbox/coder.md` segue travado e as duas caixas são tiradas pelo planejador (`inbox/README.md`). `L4-D9`: `L4-0` primeiro, e o `L4-1` entra como correção, não pela régua dos 3 ms.
- Planejador fora: o usuário pediu o desenho ao revisor. Perfil lido (32.48); Lote 4 desenhado (32.49: L4-0, L4-1).
- Integração LW-2 (a) + LW3-D1..D4 aprovada (32.47, 3 [D]). Windows: Lote 3 + LW-2 com `gpu_list_reads=verify` primeiro.
- Diff do Lote 3 + núcleo LW-2 aprovado (32.45, 4 [D]). Próximo: diff da integração LW-2 + `cache_hooks.cpp`; Windows mede o Lote 3.
- Delta 32.42 do LW-2 aprovado (32.43, 3 [D]): vai ao codador depois do lote de 4 (BC-U1-R, G1, I2, BC-S1).
- LW-2 (32.40 parte 2) revisado em 32.41: 2 [B] (inline sem `writes`; visibilidade depois do `cut_target`: fazer (a) com `Drain`). Parte 1 confere; lote de 4 segue.
- Fechamento 32.38 revisado (32.39): G1, BC-S1 seguem; BC-U1-R só reversão; I2 só em `OnCachedWrites`; LW-2 volta como desenho próprio. Pedido ao codador precisa de correção do planejador.
- Desenho 32.36 e `DesenhoArgon.md` revisados (32.37): BC-U1-R, G1, BC-S1, LW-2 aprovados; I2 com condição; 6 [B], 4 [D].
  Pedido ao Windows: spans do E combo × base (`112520`/`112720`), `invalidate empty`, `sample packets overlap`, `Finish`.
- Diff do Lote 2 (BC-U1, BC-G1) aprovado (32.34, 3 [D]); desenho em 32.31 (I1 pulado, `MemoryInvalidate` é a próxima espera).
- Diff do Lote 1 aprovado (32.25, 5 [D]); desenho aprovado em 32.23 (circuit breaker: medir o front antes de M1/B5 é decisão do usuário).
- Diff de S1/H1 aprovado (`draw-path-plan.md` 32.19, 3 [D]); antes, T1/A1/A2 e o desenho de S1/H1 (32.17).
- Diff do Lote A (A1–A6, `db6007d..153f33f`) aprovado (`architecture-plan.md` 14.7, 0 [B], 4 [D]). Antes: desenho do
  Lote A (14.5), capture_compat (`measurement.md` 5.1), C3-B3 (`draw-path-plan.md` 30.11), PD2-E4e-B1 (31.5), PD2-E5 (32.9).
- Próximo passo: Windows compila e mede o Lote 1 (critério de pronto em 32.20, com `verify` e `Unlanded` = 0); planejador decide os [D] de 32.25; Windows compila e mede Lote A, T1/A1/A2 e S1/H1 (`R busy` contra `10e9c77`).

## 2. Aguardando validação

- Lote A no Windows: compilação, imagem sem mudança, e as linhas de A3/A4/A6 só sob pressão (`architecture-plan.md` 14.6).
- Bateria Windows de `performance-roadmap.md` e `windows-pending.md`.
- G1-B2 passou na revisão do delta. Falta Windows para testar o tratador e esclarecer a trava do Mario Tennis
  (`game-notes.md` G1.9).
- A promoção de MD-D2 usa `drain` (`plan.md` 4).
- A/B de `macro_on_back` e custo de LW no FE antes de promoção.
