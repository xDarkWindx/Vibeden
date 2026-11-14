# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `c70f8c2` · `main` em `85beb24` (marco de 2026-11-14)

## 1. Agora
- Em curso: nenhum; item 37 atendido.
- Próximo passo: preparar a execução da etapa 1 conforme o fechamento aprovado · quem: planejador · pronto quando: prompt aponta para 15.13 + 15.15 e o parecer 15.16.
- Depois, em ordem: revisão da entrega completa, com testes e medidas do fechamento.
- Bloqueio: nenhum no desenho da etapa 1; implementação/validação ainda devidas.

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.16: parecer do item 37 e CL-D4.
- `gpu-produced-data-plan.md` 15.13 + 15.15: fechamento vigente da etapa 1.
- `gpu-produced-data-plan.md` 15.12 e 15.15: decisões vinculantes de corte/base e dos quatro limites.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador: CL-D4, alcance do contador de reuso · este parecer sobre `c70f8c2` · espera: decisão local no fechamento, conferida no diff.

## 5. Decisões vigentes
- Desenho aprovado não equivale a código validado. CL-B3/B4 seguem fora da etapa 1 síncrona.
- Quarto limite aceito em 15.15; não reabrir corte/base de 15.12 nem os limites decididos pelo usuário.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.
## 7. Retirado
CL-B1/B2 saem dos bloqueios do desenho da etapa 1; histórico preservado em 15.7/15.10/15.14.
## 8. Armadilhas desta tarefa
- Memoização da proveniência não pode pular os efeitos de nova sujeira/tracker após um flush.
- Zero reuso em páginas já conhecidas não prova ausência de reuso anterior à primeira classificação.
