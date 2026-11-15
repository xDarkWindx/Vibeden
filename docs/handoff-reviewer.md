# Handoff: revisor

Atualizado: 2026-11-15 · fila conferida até `dbbc07c6`; parecer no commit deste handoff

## 1. Agora
- Em curso: nenhum.
- Próximo passo: planejador/codador atender S19-B1 e devolver só o delta.
- Bloqueio: S19-B1, saída F16 RGB/RGBA pode invadir a reserva uniforme.

## 2. Leia antes de agir
- `native-shader-gaps.md` S19.1: evidência e critério de fechamento do novo bloqueante.
- S17.9 e S18.11: deltas anteriores aprovados; D2/D3 permanecem `parado`.
- `history/reviewer-2026-11-14.md` 12: Docs38-B1 fechado.
- `game-notes.md` G1.4 e G4.1: SparseLargeVector e hwopus 100 aprovados.

## 3. Aguardando validação
`windows-pending.md`; leitura não fecha aceite de produto nem avança o main.

## 4. Passagens em aberto
- Para planejador/codador: S19-B1 e deixas dos pareceres; revisor aguarda delta.
- A caixa fica para o planejador retirar ao ler esta entrega (`inbox/README.md`).

## 5. Armadilhas desta tarefa
- Half RGB/RGBA usa duas palavras de destino, mesmo quando o segundo campo é RZ.
- Sonda e controle em `/workspace/work/review-next`; nenhum código do produto alterado.
- Aprovação de SparseLargeVector não demonstra que a trava do Mario Tennis foi resolvida.
