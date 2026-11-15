# Handoff: revisor

Atualizado: 2026-11-15 · fila conferida até `fd84b053`; parecer no commit deste handoff

## 1. Agora
- Em curso: nenhum.
- Próximo passo: planejador ler S19.3 e retirar o pedido respondido da caixa.
- Bloqueio: nenhum; S19-B1 fechado, REDUX com guarda aprovado.

## 2. Leia antes de agir
- `native-shader-gaps.md` S19.3: parecer do delta e deixas S19-D1/D2/D3.
- S19.2: `c[URn]` continua recusado, aguarda desenho próprio.

## 3. Aguardando validação
`windows-pending.md`; imagem e semântica no PRAGMATA, sem avanço do main por revisão de leitura.

## 4. Passagens em aberto
- A caixa fica para o planejador retirar ao ler esta entrega (`inbox/README.md`).
- Nenhum delta bloqueante aguardado pelo revisor.

## 5. Armadilhas desta tarefa
- O executor de warp não aplica guardas Maxwell; mutação do MOV inicial sobrevive (S19-D2).
- A fronteira F16 nova tem 16 combinações no código, embora o registro diga 32 (S19-D3).
- Fetch de dev precisa de refspec explícito para atualizar origin/dev; o remoto só rastreia main por padrão.
