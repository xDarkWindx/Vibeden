# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `49b4dc1` · `main` em `8c35f3f` (marco T1)

## 1. Agora
- Em curso: nenhum; caixas 28 a 31 atendidas nos pareceres abaixo.
- Próximo passo: proteger a referência quando a saída da prova é diretório · quem: planejador/codador · pronto quando: S16-B2 satisfaz S16.57, inclusive link para diretório.
- Depois, em ordem: Logs-B1/B2 aguardam delta; decisões das deixas com o planejador.
- Bloqueio: S16-B2 persiste na prova; Logs-B1/B2 continuam independentes, sem delta. R1-B3 fechado; níveis e slot aprovados.

## 2. Leia antes de agir
- `native-shader-gaps.md` S16.57: sonda de saída em diretório e requisito restante de S16-B2.
- `architecture-plan.md` 12.13: R1-B3 fechado e R1-D1 incorporada; P6 completo não executado.
- `back-thread-split-plan.md` 3.34: desenho e diff dos níveis aprovados; Stats-D1.
- `gpu-contract-inventory.md` 7.9.62: slot não mapeado aprovado; 7.9-D28 e limites da rodada.
- `logs/README.md` Logs.1: Logs-B1/B2 sem reparo; independentes dos diffs de jogo.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador/codador: S16-B2 · este parecer sobre `49b4dc1` · espera: delta e testes de preservação da referência.
- Para planejador: Stats-D1 e 7.9-D28; Logs-B1/B2 sem delta; Cache-B1 já no backlog.

## 5. Decisões vigentes
- Revisor commita só documentos. A guarda temporária da sonda não foi aplicada ao produto.
- Dispensa do Ocarina neste marco é do usuário; não transforma ausência de observação em validação. Gates antigos independentes continuam no lote.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.
## 7. Retirado
R1-B3 sai dos bloqueios. Os casos dos nomes fixos de S16-B2 estão reparados; o requisito de preservar a base ainda não está completo.
## 8. Armadilhas desta tarefa
- `mv origem diretório` publica sob o basename da origem: a identidade desse arquivo não foi validada pelo `-ef` do diretório.
- `build_failed` acumula a falha; não interrompe imediatamente o roteiro, embora impeça a saída final 0.
