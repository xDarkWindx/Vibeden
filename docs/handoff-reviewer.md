# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `ef6f5b90` · `main` em `85beb24`.

## 1. Agora
- Em curso: nenhum.
- Próximo passo: decidir o contorno e corrigir CL-B5 a B7 · quem: planejador/codador · pronto quando: delta atende 15.21.
- Depois, em ordem: caixa 38 (`tools/docs-check`), depois diffs da rodada de velocidade; pedidos pelo planejador.
- Bloqueio: CL-B5 a B7; o consumidor `cut` não tem aceite de jogo.

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.21: parecer da caixa 39, reprodução de CL-B6 e CL-D5.
- `gpu-produced-data-plan.md` 15.20: contexto da regressão; resultado do teste `off` registrado em 15.21.
- Fechamento: 15.12, 15.13 com 15.15 e 15.17; só o delta volta.

## 3. Aguardando validação
Fonte única: `windows-pending.md`.

## 4. Passagens em aberto
- Planejador/codador: CL-B5 a B7 e decisão sobre CL-D5, em 15.21.

## 5. Decisões vigentes
- `off` resolveu os sintomas segundo o usuário; não identifica sozinho a causa dentro do consumidor.
- CL-B6 reproduz comandos antigos sem cair nos quatro limites aceitos; causa do sintoma em jogo ainda é hipótese.
- Revisor commita só documentos; retorno provisório do padrão a `off` é decisão/execução do planejador (15.20).

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.

## 7. Retirado
nenhum.

## 8. Armadilhas desta tarefa
- Verde do modelo `cut` não cobre a interação entre upload por janela, marca de página inteira e download real.
- Não confundir bit de alcance inteiro com proveniência: esta começa na faixa marcada e depois abrange páginas de lista.
