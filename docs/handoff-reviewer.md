# Handoff: revisor
Atualizado: 2026-11-10 · `dev` revisto em `3b008ef` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: 7.5 · com planejador · volta: delta de desenho para 7.5-B2 (tardio), depois o diff.
- Próximo passo: abrir o delta de 7.5-B2 · quem: planejador · pronto quando: fechamento diz como um fence com cauda selada no commit deixa de nascer stub.
- Depois, em ordem: revisão do delta de 7.5-B2; `2a836bf` e as duas reorganizações de docs de 2026-11-09; segunda passada da auditoria nas áreas não lidas, se pedida.
- Bloqueio: 7.5-B2, com o planejador; bloqueia o `main`.

## 2. Leia antes de agir
- `history/audit-2026-11-10.md`: alcance da auditoria, o que não foi lido e os quatro pontos para o planejador.
- `gpu-contract-inventory.md` 7.5.19 e 7.9.13: o deadlock e o que fecha 7.5-B2; E1 aprovada, 7.9-D5 a D7 com o planejador.

## 3. Aguardando validação
Nenhuma entrega nova de código nesta revisão; lote Windows em `handoff-planner.md` 3.
## 4. Passagens em aberto
- Para planejador: 7.5-B2 (tardio) · `c41d8ef` · espera: delta de desenho e pedido ao codador.
- Para planejador: 7.9-D5, 7.9-D7, 7.5-D1 e 7.5-D2 (custo dos segmentos, `gpu-contract-inventory.md` 7.5.20) · `c41d8ef` · espera: decisão no fechamento, sem volta ao revisor.
- Para planejador: leituras das rodadas em `gpu-contract-inventory.md` 7.9.14 a 7.9.16 · espera: análise, linhas do registro, abrir a E2, e span próprio do `PrepareCounter` no delta do 7.5.

## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| SIGSEGV não conta como kill; não reabrir item fechado por associação a lote | gatilhos do AGENTS 2 | `game-notes.md` C1.4; `AGENTS.md` 2 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
| Harness com substituto de cache só vale se reproduz a ordem das chamadas da produção | — | `gpu-contract-inventory.md` 7.5.19 |

## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); A/B 7.5 (`gpu-contract-inventory.md` 7.5.18), agora depois de 7.5-B2;
S10-D e S11-D com o planejador (`handoff-planner.md` 6); áreas não auditadas (`history/audit-2026-11-10.md` 2).

## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1 (rearme do rastreio), retirado só para o braço base | lá `written` caiu (7.9.14); com a escrita a 8 MiB sobe 73% por quadro e volta a ser candidato (7.9.15) |
| "Drain cria fence regular antes de esperar published" e "não identifiquei ciclo novo" (7.5.18) | só valem com o pacote em `pending_flush` antes do `SignalFence`; a cauda é selada dentro do commit (7.5.19) |

## 8. Armadilhas desta tarefa
Seções antigas podem estar em `history/*-record.md`; confira o ponteiro do doc.
