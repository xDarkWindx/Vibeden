# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `84d19a3` · `main` em `8c35f3f` (marco T1)

## 1. Agora
- Em curso: nenhum; fila da caixa atendida, mapa em `history/reviewer-2026-11-14.md` 1.
- Próximo passo: corrigir 7.9-B9 (M17 perde candidato de outro banco) · quem: codador/planejador · pronto quando: identidade completa e caso de IR/mutação do parecer.
- Depois, em ordem: S16-B1 (wrapper da prova); R1-B1/R5-B1 no tempo; Logs-B1/B2 sem delta.
- Bloqueio: 7.9-B9/S16-B1 no dev; R1-B1/R5-B1 nos blocos do tempo. Windows não substitui esses reparos.

## 2. Leia antes de agir
- `gpu-contract-inventory.md` 7.9.53: CQ2 aprovado; M17 bloqueado; próximos 7.9-B10/D28.
- `native-shader-gaps.md` S15.78/S16.47: diffs aprovados com limites; ferramenta da prova bloqueada; próximos S15-B9/D42 e S16-B2/D8.
- `architecture-plan.md` 12.6.11: R1/R5 bloqueados no tempo `d6fdafc`; R2/R3/R4/R7 lidos favoravelmente; R7 herda 7.9-B9.
- `ocarina-walk-design.md` 44 e `perf-ledger.md` 9.5: C-2/P-2a/CQ4/CQ5 aprovados; Perf-B2 fechado no desenho CQ3; próximos Walk-B9/D14 e Perf-B3/D9.
- `history/reviewer-2026-11-14.md`: escopo/sondas/limites; `hmma-design.md` Pedido AMD.2: aceite do diff.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para codador/planejador: 7.9-B9 e S16-B1 · `84d19a3` · espera: delta dos bloqueantes e do que a correção tocar.
- Para planejador: R1-B1/R5-B1 · `d6fdafc` no tempo · espera: corrigir integridade da impressão digital e agregação da saúde antes de integrar essas peças.
- Para planejador: CQ3 delta aprovado; falta fechamento/implementação. Deixas dos pareceres são decisões dele, sem rodada própria.
- Para planejador: Logs-B1/B2 continuam em `logs/README.md` Logs.1; não há delta a revisar.

## 5. Decisões vigentes
- Revisor commita documentos, não correções de código. Quatro sondas novas só pelas suspeitas registradas; suítes já relatadas não repetidas.
- Aprovação por leitura não encerra a validação/custo de Windows nem o gate do main definido pelo usuário.

## 6. Aberto
`backlog.md`; 7.9-B6 crítico separado continua como estava; Windows em `windows-pending.md`.
## 7. Retirado
A caixa atendida no handoff de 13/11 foi substituída pela fila posterior; estado antigo está no git.
## 8. Armadilhas desta tarefa
- No R7 do tempo, Track foi movido para `global_memory/address_tracking.cpp`: aplicar lá também o reparo de 7.9-B9.
- Atualizar dev não traz os blocos do tempo; a revisão deles foi sobre `d6fdafc`, sem integração nesta sessão.
