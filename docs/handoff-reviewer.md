# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `1c5147f` · `main` em `85beb24` (marco de 2026-11-14)

## 1. Agora
- Em curso: nenhum; item 36 atendido.
- Próximo passo: fechar a inicialização da proveniência e alinhar o limite de primeira leitura fora da janela · quem: planejador · pronto quando: requisitos restantes de 15.14 atendidos.
- Depois, em ordem: revisão só do delta desses requisitos, sem reabrir corte/base de 15.12.
- Bloqueio: CL-B2 (download antes da inscrição) e CL-B1 (quarto limite de 15.13 6(i)).

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.14: parecer do item 36 e critérios restantes.
- `gpu-produced-data-plan.md` 15.12: decisão do usuário sobre versão e limites, vinculante.
- `gpu-produced-data-plan.md` 15.13: fechamento atual, com os reparos parciais aceitos.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador: CL-B1/B2 restantes · este parecer sobre `1c5147f` · espera: reparo do bootstrap e alinhamento do limite adicional.

## 5. Decisões vigentes
- Corte/base e reuso CPU sobre palavra GPU, remapeamento e retomada são os de 15.12; não voltam à revisão por divergência anterior.
- CL-B3/B4 continuam fora da etapa 1 síncrona; efeitos de nova escrita e nome cut aceitos no desenho.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.
## 7. Retirado
Exigência da versão anterior à decisão 15.12 não se aplica ao recorte decidido pelo usuário.
## 8. Armadilhas desta tarefa
- Download anterior à primeira inscrição da página também limpa a sujeira; registro pegajoso que começa depois não recupera a proveniência.
- Um limite explicitado pelo desenho não amplia sozinho os três limites decididos pelo usuário.
