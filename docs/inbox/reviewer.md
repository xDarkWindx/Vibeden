# Pedido em aberto ao revisor

```text
Papel: revisor. Traga o topo do `dev`.
Peça: EXP35, peças 1 e 2 de 10.65.1, diff; nova. São as duas que mudam o caminho padrão (exatas, sempre ligadas):
`host_ptr` sem o 2º walk em `HandleRasterizerWrite` e o recheck do LW-B1 com fence `seq_cst` + `load(acquire)`. As
peças 3 e 4 (`collect-*`, desligadas) só vêm se forem promovidas.
Faixa: `3db0dde` e `6d26a58` (o argumento de equivalência está no relato). Classe: contrato.
Desenho ou fechamento: `critical-path-study.md` 10.65.1 com 10.66. Relato: 10.70 (leitura em 10.71).
Já rodou, não repetir: `validation-log.md`, linha de 2026-11-28 do delta do EXP35.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```
