# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `d1930fc` · `main` em `8c35f3f` (marco T1)

## 1. Agora
- Em curso: nenhum; caixa 26 e 27 atendida nos pareceres 12.10/S16.53/3.28.
- Próximo passo: completar S16-B2, proteger a referência dos artefatos temporários da própria prova · quem: planejador/codador · pronto quando: base em digests.new não dá EQUAL indevido nem é removida.
- Depois, em ordem: R1-B3 (roteiro aceita compilação falhada); Logs-B1/B2 sem delta. Cache-B1 continua no backlog por decisão do planejador.
- Bloqueio: prova S16 por S16-B2; aceite de R1 pelo novo R1-B3. R1-B2 e Stats-B1 fechados. A rodada Windows mantém o roteiro existente.

## 2. Leia antes de agir
- `native-shader-gaps.md` S16.53: delta incompleto do mesmo S16-B2, sonda de alias do temporário; próximo S16-B3/D8.
- `architecture-plan.md` 12.10: R1-B2 fechado; R1-B3 novo (13 verdes com build falho); R1-D1 delimita P6 histórico; próximo R1-B4/D2.
- `back-thread-split-plan.md` 3.28: Stats-B1 fechado, desvio do id de intervalo aceito; próximo Stats-B2/D1.
- `architecture-plan.md` 12.8: Cache-B1 confirmado e mantido no backlog, sem entrega nova.
- `history/reviewer-structure-2026-11-14.md`: revisão estrutural anterior e inventário; estados atuais dos deltas nos docs acima.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador/codador: S16-B2 (mesmo requisito incompleto) e R1-B3 (teste novo) · `d1930fc` · espera: delta e o que cada reparo tocar.
- Para planejador: decidir R1-D1 (P6 com script histórico); Logs-B1/B2 sem delta; CQ3 espera fechamento/implementação. Cache-B1 já encaminhado ao backlog.

## 5. Decisões vigentes
- Revisor commita só documentos. Duas sondas novas pelas suspeitas registradas; nenhum roteiro repetido em condição normal.
- Stats-B1 aprovado, falta MSVC/duas partidas no lote; R1-B2 não se estende ao P6 que executa script anterior ao reparo.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.
## 7. Retirado
R1-B2 e Stats-B1 saem das passagens bloqueadas, conforme os deltas revisados; os pareceres anteriores ficam no histórico dos itens.
## 8. Armadilhas desta tarefa
- Recusar alias entre saída final e base não protege a base que coincide com um temporário escrito antes da comparação.
- Em build_identity_tests.sh, carimbo vazio pode passar como rebuild; o ir_suite.sh retorna erro corretamente, quem perde o status é o teste.
