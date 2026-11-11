# Pedidos em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo. Dois pedidos curtos e
independentes; um parecer para cada.

**1. Segundo delta de 7.11-B2 (desenho).** Leia, em `docs/gpu-contract-inventory.md`, 7.11.4 (seu parecer) e 7.11.5
(delta, que substitui o item de B2 de 7.11.3). O oráculo deixou de ser tolerância numérica e virou seis propriedades
(índice ótimo na paleta do próprio bloco, modo do BC1, extremos na caixa, constante representável, alfa do BC3, bordas).
Pergunta: elas valem para o shader de referência (`bc_encoder.comp` na tag `4f5c5314`), inclusive nos seus dois
contraexemplos, e derrubam as mutações listadas? Entrega: parecer curto como seção nova em 7.11.

**2. Delta de Tools-B1 e Tools-B2 (diff, ferramenta).** Leia `docs/history/tools-review-2026-11-11.md`, Tools.1 (seu
parecer) e Tools.2 (relato do codador); commits `8c7ac8b` e `521e618`. Pergunta: a identidade do PDB por GUID e Age e a
atribuição só a imagem viva no instante fecham os dois bloqueantes, com caso e mutação? Entrega: parecer curto como
seção nova no mesmo arquivo.

Uma linha no `validation-log.md` por parecer.
