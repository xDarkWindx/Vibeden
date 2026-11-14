# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `9fb206d` · `main` em `8c35f3f` (marco T1)

## 1. Agora
- Em curso: nenhum; revisão estrutural da faixa `8c35f3f..9fb206d` em 12 grupos concluída, com inventário em `history/reviewer-structure-2026-11-14.md` 1–3.
- Próximo passo: encaminhar R1-B2, identidade da árvore dos objetos usados na impressão digital · quem: planejador/codador · pronto quando: duas raízes preparadas antes dos builds não compartilham objeto errado.
- Depois, em ordem: S16-B2 (referência da prova); Stats-B1 (contadores por partida); Logs-B1/B2 sem delta. Cache-B1 é preexistente independente, com prioridade do backlog.
- Bloqueio: aceite da ferramenta R1 por R1-B2, da prova por S16-B2 e do reinício de BackStats por Stats-B1. A rodada Windows existente não ganha dependência desses reparos.

## 2. Leia antes de agir
- `history/reviewer-structure-2026-11-14.md` e inventário TSV: 1.174 commits, 459 com src/tools; alcance real, três sondas e limites.
- `architecture-plan.md` 12.6.16/12.7: R1-B1/R5-B1 fechados; R1-B2 novo; Cache-B1 fora da faixa, worker consulta canal vivo.
- `native-shader-gaps.md` S16.50: S16-B1 fechado; S16-B2 (tardio), comparação após substituir a referência; próximo S16-B3/D8.
- `back-thread-split-plan.md` 3.24: Stats-B1 (tardio), contadores de intervalo sobrevivem à sessão; próximo Stats-B2/D1.
- `gpu-contract-inventory.md` 7.9.57: 7.9-B9 fechado, M17 aprovado; próximos 7.9-B10/D28. R5 aprovado em `architecture-plan.md` 12.6.16.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador/codador: R1-B2/S16-B2/Stats-B1 · `9fb206d` · espera: delta de cada bloqueante e do que a correção tocar.
- Para planejador: Cache-B1 crítico deduzido independente, no `backlog.md`; Logs-B1/B2 continuam sem delta; CQ3 ainda espera fechamento/implementação.

## 5. Decisões vigentes
- Revisor commita só documentos. Três sondas novas pelas suspeitas registradas; testes relatados coerentes não repetidos. Cache-B1 só leitura.
- Os quatro bloqueantes do parecer anterior foram fechados nos deltas integrados; aprovação não encerra Windows/custo nem o gate do main.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.
## 7. Retirado
A limitação do parecer anterior à caixa foi ampliada pela revisão estrutural; o escopo de cada um permanece no respectivo registro.
## 8. Armadilhas desta tarefa
- Não confundir inventário de caminhos com leitura linha a linha: a revisão foi de contratos e ligações por estrutura.
- Não usar a mesma saída de build em árvores diferentes como prova de qual árvore produziu o objeto; R1-B2 tem reprodução sem paralelismo.
- R1-B2 não invalida automaticamente relato com saídas separadas; Cache-B1 não é regressão causada pela faixa revisada.
