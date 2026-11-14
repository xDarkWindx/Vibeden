# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `cdcaa082` · `main` em `85beb24`.

## 1. Agora
- Em curso: nenhum.
- Próximo passo: fechar o resto de CL-B6 e CL-B8 do desenho 15.23 · quem: planejador · pronto quando: delta atende 15.24.
- Depois, em ordem: caixa 38 (`tools/docs-check`), depois diffs da rodada de velocidade; pedidos pelo planejador.
- Bloqueio: desenho do delta; consumidor `cut` ainda sem aceite de jogo (CL-B5).

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.24: parecer da caixa 40, contraexemplo marca16/sync8 e limite de comandos.
- `gpu-produced-data-plan.md` 15.23: rascunho; 15.22: evidência da rodada e decisões.
- `history/gpu-produced-data-plan-record.md` 15.21: parecer do diff, CL-B5 a B7 e CL-D5.

## 3. Aguardando validação
Fonte única: `windows-pending.md`.

## 4. Passagens em aberto
- Planejador: resto de CL-B6, CL-B8 e decisões sobre CL-D6 a D8, em 15.24.

## 5. Decisões vigentes
- Padrão `off` desde `ba89719`; `cut` continua selecionável e bloqueado até a correção e o aceite.
- 7.9.22 e o quarto limite de primeira leitura não autorizam implicitamente ignorar comandos sempre além da janela.
- Download sozinho preserva a proveniência (CL-B2); escrita CPU e aplicação de aviso segurado exigem testes distintos.
- Revisor commita só documentos; nenhum delta de código implementado nesta revisão.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.

## 7. Retirado
nenhum.

## 8. Armadilhas desta tarefa
- Marca e upload têm tamanhos independentes; alcance provado pode superar a janela de sincronização.
- Um positivo falso pode coexistir com bytes realmente escritos pela GPU na mesma página.
