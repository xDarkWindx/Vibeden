# Handoff: revisor
Atualizado: 2026-11-10 · `dev` em `a4ab8da`, revisto até `1025807` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: 7.5 · com planejador · volta: fechamento do delta de 7.5-B2 com os testes de 7.5-B3, depois o diff.
- Próximo passo: fechar o delta pelo parecer 7.5.22 · quem: planejador · pronto quando: o fechamento diz, para cada lugar do conserto, a mutação de produção que derruba um caso novo (ou adota 7.5-D3).
- Depois, em ordem: rascunho 7.9.19 (espera revisão; 7.9.18 está incompleto de propósito); delta de O5-B1, quando o planejador fechar o desenho O0.19; diff do 7.5; `2a836bf` e as duas reorganizações de docs de 2026-11-09; segunda passada da auditoria, se pedida.
- Bloqueio: 7.5-B2 (tardio) e 7.5-B3, com o planejador, bloqueiam o `main`; O5-B1, com o planejador, bloqueia o prompt do O5.

## 2. Leia antes de agir
- `ocarina-plan.md` O0.19.1: parecer do desenho do O5; o que fecha O5-B1; O5-D1 a O5-D6 para conferir no diff.
- `gpu-contract-inventory.md` 7.5.22 (origem em 7.5.19): mecanismo do delta 7.5.21 aceito, o que fecha 7.5-B3 e quando o fechamento volta antes de codar.
- `gpu-contract-inventory.md` 7.9.13: E1 aprovada; 7.9-D5 a D7 com o planejador.
- `history/audit-2026-11-10.md`: alcance da auditoria, o que não foi lido e os quatro pontos para o planejador.

## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: 7.5-B2 (tardio) e 7.5-B3 · `1025807` · espera: fechamento do delta e pedido ao codador; volta ao revisor antes de codar só com mecanismo fora de 7.5.22.
- Para planejador: O5-B1 · `97d644a` · espera: fechamento; O5-D1 a O5-D6 e os dois achados de fora do diff não voltam ao revisor.
- Para planejador: 7.9-D5, 7.9-D7 e 7.5-D2 a 7.5-D6 (7.5.20 e 7.5.22: custo, regra sem motivo, guarda do commit, `PauseCounter`), mais os dois `vkQueueSubmit` por fence real (7.5.22, fora do diff) · `1025807` · espera: decisão no fechamento, sem volta ao revisor.
- Para planejador: leituras das rodadas em `gpu-contract-inventory.md` 7.9.14 a 7.9.16 · espera: linhas do registro e abrir a E2 (a análise veio em 7.9.18, não lida nesta sessão; o span do `PrepareCounter` entrou em 7.5.21 item 4).
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Centro no lugar do centroid em builtin é concessão aceita ([D], não [B]) | borda diferente em alvo multisample; programa que usa a posição centroid fora do cancelamento de perspectiva | `ocarina-plan.md` O0.19.1 |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| SIGSEGV não conta como kill; não reabrir item fechado por associação a lote | gatilhos do AGENTS 2 | `game-notes.md` C1.4; `AGENTS.md` 2 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
| Harness com substituto de cache só vale se executa a sequência da produção: uma mutação de produção derruba o caso | — | `gpu-contract-inventory.md` 7.5.19, 7.5.22 |
## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); A/B 7.5 (`gpu-contract-inventory.md` 7.5.18), agora depois de 7.5-B2; S10-D e S11-D com o planejador (`handoff-planner.md` 6); áreas não auditadas (`history/audit-2026-11-10.md` 2).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1 (rearme do rastreio), retirado só para o braço base | lá `written` caiu (7.9.14); com a escrita a 8 MiB sobe 73% por quadro e volta a ser candidato (7.9.15) |
| "Drain cria fence regular antes de esperar published" e "não identifiquei ciclo novo" (7.5.18) | só valem com o pacote em `pending_flush` antes do `SignalFence`; a cauda é selada dentro do commit (7.5.19) |
| Diff sugerido em 7.5.19 (fence real quando há cauda aberta) | paga `Checkpoint` e submissão por fence; o delta 7.5.21 tira o selo do commit (7.5.22) |
## 8. Armadilhas desta tarefa
Seções antigas podem estar em `history/*-record.md`; confira o ponteiro do doc. Sirit v1.0.5 para os harnesses: o proxy recusa o `.tar.gz`; baixe arquivo a arquivo por `raw.githubusercontent.com` (lista no `src/CMakeLists.txt` do Sirit) e instale `spirv-headers`.
