# Pedido em aberto ao revisor

O E2-3 foi apagado (`10.55`) e o E2-2 ficou `off` sem ganho (`10.52`): o diff do E2-2 só vem à revisão se for promovido.

```text
Papel: revisor. Traga o topo do `dev`.
Peça: D1, diff; delta de D1-B1 e D1-D1 (10.44). Decide também se o D1 fecha.
Faixa: `3eeab04..ee48572` (7 commits; 3 são de mutantes que não compilavam). Classe: contrato. A chave do `TickFrame`
(D1-D1) saiu depois, em `10.55` (`3430221`).
Desenho ou fechamento: `critical-path-study.md` 10.47 com 10.49. Relato: 10.50.
Evidência em jogo: 10.52 (braços `D1-0`/`D1-1`): `differing 0 reads, 0 bytes` nos quatro braços; `raced after check` 1
no Ocarina nas duas chaves (~1,5 KiB, detectado e contado), 0 no FE.
Já rodou, não repetir: `validation-log.md`, linha de 2026-11-27 do delta do D1.
Mecânicas desde o último lote: `7810620` (tabela do `stats_sites`).
Resposta: modelo 4.4; a resposta é o commit do parecer.
```
