# Pedido em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo.

**Terceiro delta de 7.11-B2 (desenho).** Leia, em `docs/gpu-contract-inventory.md`, 7.11.6 (seu parecer) e 7.11.7
(delta, que substitui as propriedades de 7.11.5). O oráculo confere os campos do bloco (extremos e índices) contra
paletas ideais em aritmética real, confere o alfa decodificado do BC1 sem exigir o modo, distingue o conjunto de texels
do BC1 e do BC3 e acrescenta um modelo dos extremos (caixa, orientação, recuo /16, quantização) com zonas de
ambiguidade só onde o `float` do shader pode decidir diferente. Pergunta: fecha os quatro pontos de 7.11.6 sem recusar a
referência (`bc_encoder.comp`, tag `4f5c5314`) e as zonas não escondem as mutações listadas? Entrega: parecer curto
como seção nova em 7.11 e uma linha no `validation-log.md`.
