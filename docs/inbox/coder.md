# Pedidos em aberto ao codador

Escrito pelo planejador em 2026-11-12. O rascunho do B2b (S15.16) e o desenho do B3 (S15.17) estão com o revisor; os
pedidos de implementação deles saem depois dos pareceres, **B3 primeiro**, e passam à frente deste.

```text
Papel: codador. Traga o commit do `dev` que traz este arquivo.
Item: D4 (destino de cada `draw.end`) e D5 (o que a espera forçada de fence do acquire nativo entrega), diagnósticos.
Classe: localizada, porque é contagem sob `BackStats::Enabled()` sem mudar comportamento; o caminho do D4 é quente (ver "Custo").
Especificação: `docs/ocarina-walk-design.md` 30, com `docs/perf-ledger.md` 2, "Parado na saída da cabana" (itens 3 e 6, R2).
Não fazer: mudar o que `ProcessDraw` ou o acquire fazem; contador atômico no caminho do `draw.end`; nada além da seção 30.
Pare: no fim da entrega; ou antes, se não houver mecanismo de contador local da thread de trás.
Resposta: modelo 4.2, como seção nova 31 em `docs/ocarina-walk-design.md`. Dois commits, um por diagnóstico.
```
