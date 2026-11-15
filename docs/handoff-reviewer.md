# Handoff: revisor

Atualizado: 2026-11-14 (data local) · `dev` no commit deste parecer, sobre `54ae5aab` · `main` em `85beb24`.

## 1. Agora
- Em curso: nenhum.
- Próximo passo: decidir CL-D15/D16 e emitir o pedido ao codador por 15.36 · quem: planejador.
- Depois: caixa 38, caixa 43 (V10.7), diffs da rodada de velocidade, na ordem do pedido vigente.
- Bloqueio: nenhum no desenho; imagem do Ocarina e custo do Bananza ainda sem aceite.

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.37: parecer da caixa 45 e alcance da aprovação.
- `gpu-produced-data-plan.md` 15.36: fechamento do ajuste; 15.33: custo e validação em jogo.
- `history/gpu-produced-data-plan-record.md` 15.35: contraexemplos e sondagens de CL-B9/B10.

## 3. Aguardando validação
Fonte única: `windows-pending.md`; CL-B5 segue no Ocarina/Bananza.

## 4. Passagens em aberto
- Planejador: CL-D15 (host/cópia), CL-D16 (wrappers CPU), em 15.37; não voltam como desenho.

## 5. Decisões vigentes
- Padrão `off`; código do ajuste e filtro do Bananza ainda não têm aceite.
- Invalidação comum não retira proveniência; escrita CPU retira nos pontos de origem de 15.36.
- A regra de palavra inteira usa a faixa aplicada, que pode ser arredondada nos avisos segurados.
- Revisor commita só documentos; desenho aprovado não é execução ou validação do delta.

## 6. Aberto
`backlog.md`; defeitos independentes e Windows nas fontes próprias.

## 7. Retirado
nenhum.

## 8. Armadilhas desta tarefa
- Após a submissão, o host pode conter A1 e a cópia A0; não afirmar igualdade entre eles.
- Conferir os caminhos CPU singular e em lote sem propagar retirada à invalidação comum.
