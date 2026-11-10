# Handoff: revisor
Atualizado: 2026-11-10 · `dev` em `8d604b1`, revisto até `97d644a` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: 7.5-B2, delta de desenho (`gpu-contract-inventory.md` 7.5.21, rascunho em `1025807`) · com revisor · volta: parecer do delta.
- Próximo passo: revisar o delta 7.5.21 · quem: revisor · pronto quando: parecer commitado no doc do item.
- Depois, em ordem: rascunho 7.9.19 (espera revisão; 7.9.18 está incompleto de propósito); delta de O5-B1, quando o planejador fechar o desenho O0.19; diff do 7.5; `2a836bf` e as duas reorganizações de docs de 2026-11-09; segunda passada da auditoria, se pedida.
- Bloqueio: 7.5-B2 bloqueia o `main`; O5-B1, com o planejador, bloqueia o prompt do O5.

## 2. Leia antes de agir
- `ocarina-plan.md` O0.19.1: parecer do desenho do O5; o que fecha O5-B1; O5-D1 a O5-D6 para conferir no diff.
- `gpu-contract-inventory.md` 7.5.19 e 7.5.21: o deadlock, o que fecha 7.5-B2 e o delta a revisar.
- `gpu-contract-inventory.md` 7.9.13: E1 aprovada; 7.9-D5 a D7 com o planejador.
- `history/audit-2026-11-10.md`: alcance da auditoria, o que não foi lido e os quatro pontos para o planejador.

## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: O5-B1 · `97d644a` · espera: fechamento; O5-D1 a O5-D6 e os dois achados de fora do diff não voltam ao revisor.
- Para planejador: 7.9-D5, 7.9-D7, 7.5-D1 e 7.5-D2 (custo dos segmentos, `gpu-contract-inventory.md` 7.5.20) · `c41d8ef` · espera: decisão no fechamento, sem volta ao revisor.
- Para planejador: leituras das rodadas em `gpu-contract-inventory.md` 7.9.14 a 7.9.16 · espera: linhas do registro, abrir a E2 e span próprio do `PrepareCounter` (a análise veio em 7.9.18, não lida nesta sessão).

## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Centro no lugar do centroid em builtin é concessão aceita ([D], não [B]) | borda diferente em alvo multisample; programa que usa a posição centroid fora do cancelamento de perspectiva | `ocarina-plan.md` O0.19.1 |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| SIGSEGV não conta como kill; não reabrir item fechado por associação a lote | gatilhos do AGENTS 2 | `game-notes.md` C1.4; `AGENTS.md` 2 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
| Harness com substituto de cache só vale se reproduz a ordem das chamadas da produção | — | `gpu-contract-inventory.md` 7.5.19 |

## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); A/B 7.5 (`gpu-contract-inventory.md` 7.5.18), agora depois de 7.5-B2; S10-D e S11-D com o planejador (`handoff-planner.md` 6); áreas não auditadas (`history/audit-2026-11-10.md` 2).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1 (rearme do rastreio), retirado só para o braço base | lá `written` caiu (7.9.14); com a escrita a 8 MiB sobe 73% por quadro e volta a ser candidato (7.9.15) |
| "Drain cria fence regular antes de esperar published" e "não identifiquei ciclo novo" (7.5.18) | só valem com o pacote em `pending_flush` antes do `SignalFence`; a cauda é selada dentro do commit (7.5.19) |
## 8. Armadilhas desta tarefa
Seções antigas podem estar em `history/*-record.md`; confira o ponteiro do doc. Sirit v1.0.5 para os harnesses: o proxy recusa o `.tar.gz`; baixe arquivo a arquivo por `raw.githubusercontent.com` (lista no `src/CMakeLists.txt` do Sirit) e instale `spirv-headers`.
