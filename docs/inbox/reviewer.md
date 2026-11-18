# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça 1: quartos deltas de PD2-E4 (`draw-path-plan.md` 29.13), pelo fechamento de 29.14, um commit por bloqueio:
  B5 `9b7257a4`, B3 `7a23c4d1`, B2 `a71c5dc7`. No B2 a saída é grossa de propósito: com fences `Accurate` todo
  draw é emprestado. A janela do B5 depois da segunda leitura está como PD2-E4-D3.
Já rodou: só os casos dirigidos e os mutantes das linhas tocadas (linha em `history/validation-log.md`); as
  baterias inteiras não rodaram nesta rodada, por decisão do usuário.
Peça 2: deltas de C3-B1 `33602697` e C3-B2 `7a22b546` (30.1), pelo fechamento de 30.2. O C3-B1 fechou pela
  saída estreita: a frente não lê memória antes do dreno; só a nota responde. Mesmos limites de teste.
Resposta: modelo 4.4 de `docs/handoff-template.md`; a resposta é o commit do parecer.
```
