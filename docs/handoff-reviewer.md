# Handoff: revisor

Atualizado: 2026-11-14 (data local) · `dev` no commit deste parecer, sobre `c53f9493` · `main` em `85beb24`.

## 1. Agora
- Em curso: nenhum.
- Próximo passo: fechar CL-B9/B10 de 15.35 · quem: planejador · pronto quando: delta distingue escritores e granularidade.
- Depois: caixa 38, caixa 43 (V10.7), diffs da rodada de velocidade, na ordem do pedido vigente.
- Bloqueio: desenho 15.34; imagem do Ocarina e custo do Bananza ainda sem aceite.

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.35: parecer da caixa 44 e sondagens.
- `gpu-produced-data-plan.md` 15.34: ajuste proposto; 15.33: custo e validação em jogo.
- `history/gpu-produced-data-plan-record.md` 15.24 e 15.30: referência e última revisão de código.

## 3. Aguardando validação
Fonte única: `windows-pending.md`; CL-B5 segue no Ocarina/Bananza.

## 4. Passagens em aberto
- Planejador: CL-B9 (invalidação não é novo escritor), CL-B10 (grão do aviso), CL-D14 (custo aplicado), em 15.35.

## 5. Decisões vigentes
- Padrão `off`; o ajuste e o filtro do Bananza ainda não têm aceite.
- Apagar no hook WriteMemory indiscriminadamente pode perder proveniência depois de flush preservador.
- Um aviso aplicado de 4 B pode ter vindo de escrita de 1 B; o contrato deve dizer qual cobertura importa.
- Revisor commita só documentos; as sondagens não são execução de jogo nem implementação do delta.

## 6. Aberto
`backlog.md`; defeitos independentes e Windows nas fontes próprias.

## 7. Retirado
nenhum.

## 8. Armadilhas desta tarefa
- Um teste direto do helper não cobre o arredondamento Collect/Gather.
- Não inferir CPU depois da submissão apenas do contador de reuso.
