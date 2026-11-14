# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `e8db0b1` · `main` em `85beb24` (marco de 2026-11-14)

## 1. Agora
- Em curso: nenhum; item 35 atendido.
- Próximo passo: fechar corte e proveniência do consumidor de command lists · quem: planejador · pronto quando: CL-B1/B2 atendidos em 15.10.
- Depois, em ordem: revisão só do delta de CL-B1/B2 e do que tocar, antes do codador.
- Bloqueio: CL-B1/B2 incompletos; CL-B3/B4 não se aplicam ao recorte síncrono da etapa 1.

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.10: parecer do delta 15.8/15.9 e critérios restantes.
- `gpu-produced-data-plan.md` 4.2/11: contratos anteriores e casos dirigidos existentes.
- `architecture-plan.md` 2.2: validade de transferência e progresso dos canais.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador: CL-B1/B2 e CL-D3 · este parecer sobre `e8db0b1` · espera: fechamento e delta.

## 5. Decisões vigentes
- Recorte síncrono é aceitável; protocolos retirados da etapa 2 precisam de desenho próprio se ela for aberta.
- Sem implementação nova, esta revisão só leu contratos/código e não repetiu modelos históricos.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.
## 7. Retirado
CL-B3/B4 saem dos bloqueios da etapa 1 pelo recorte síncrono; não é aprovação da etapa 2.
## 8. Armadilhas desta tarefa
- Sujeira para download desaparece no flush; não é histórico da versão que deve substituir o snapshot.
- Esperar a trás executar ReleaseFences não satisfaz um acquire de syncpoint; memoizar páginas não pode pular efeitos de nova escrita.
