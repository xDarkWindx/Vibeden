# Registro de `findings.md`

Linhas movidas de `docs/findings.md` para caber no teto, com o texto como estava; todas de grau "retirada". Só consulta:
o que vale hoje está no doc.

<!-- moved from docs/findings.md on 2026-12-02 by the coder (FN2), to make room under its budget -->

## Desempenho: onde o tempo vai

| Pergunta | Resposta | Grau | Onde |
| --- | --- | --- | --- |
| O dobro de FPS no Ocarina podia vir de o jogo mandar menos trabalho na referência? | Era hipótese (oclusão, tempo de GPU lido, culling por compute); a medida C-R mostrou trabalho igual por quadro, então é custo. | retirada | `perf-ledger.md` 2 "Parado na saída da cabana", terceira leitura; 2 "Noite de 2026-11-12" |

## Desempenho: ideias avaliadas e descartadas

| Pergunta | Resposta | Grau | Onde |
| --- | --- | --- | --- |
| A fila "macro lendo memória sem dreno é o maior ganho" vale? | Não: dos ~21 ms de frente esperando só ~2,5 ms são paralelismo perdido; a referência reverteu o estreitamento (274ce2d1). Retirada junto com "filtrar escrita repetida" e "relógio mais barato". | retirada | `speed-round.md` V8.2 |

## Shaders nativos

| Pergunta | Resposta | Grau | Onde |
| --- | --- | --- | --- |
| As congeladas do Ocarina vêm das rejeições de compute? | Não: os atrasos começam antes da primeira rejeição e o p99 é igual com 26.624, 21.504 ou 6.144 dispatches pulados. | retirada | `native-shader-gaps.md` "Famílias já tratadas", Rejeição e diagnóstico (S4); `ocarina-plan.md` "Congeladas na abertura" |
