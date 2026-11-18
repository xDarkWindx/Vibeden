# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`). Este junta as duas peças pendentes; um parecer para cada uma.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça 1: segundo delta de C3-B2 (`draw-path-plan.md` 30.3), pelo fechamento de 30.4: `614f5bea`. A trás publica a
  liberação anotada no endereço de dispositivo que a frente traduziu, sem traduzir de novo.
Peça 2: quintos deltas de E4 sobre o seu parecer de `843d909a` (`draw-path-plan.md` 29.16): `81ff3b9` (B6, E conhecida
  desde o bind; B8, terceira thread contada com R ociosa), `401edc2` (B7, draw de envio segurado contado), `2626d6b`
  (D5, banco de queries pela conclusão do dispositivo). D4 mantida, com o motivo em 29.16: conteste com evidência se
  discordar.
Já rodou: peça 1, só os casos dirigidos e os mutantes das linhas tocadas; peça 2, frame-stats 374 casos em O2, TSan e
  ASan, 6 mutantes, msvc-check 0 achados (linhas em `history/validation-log.md`). A fiação de B6, B7 e D5 no
  rasterizador, no scheduler e no cache de queries não tem harness: confira por leitura ou pelas suas verificações
  dirigidas.
Resposta: modelo 4.4 de `docs/handoff-template.md`, um parecer por peça (30.5 e 29.17); a resposta é o commit do parecer.
```
