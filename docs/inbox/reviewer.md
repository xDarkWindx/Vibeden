# Pedido em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo.

**Delta de 7.11-B3 (desenho, tardio).** Leia, em `docs/gpu-contract-inventory.md`, 7.11.8 (seu parecer) e 7.11.9
(delta, que substitui a propriedade 5 de 7.11.7). A paleta ideal de alfa do BC3 passa a seguir o modo que os bytes
selecionam (oito valores com `a0 > a1`; seis mais 0 e 255 com `a0 <= a1`), com o caso de alfa constante 128 e as
mutações que forçam os índices 7 e 6. Pergunta: fecha B3, a referência passa e as duas mutações caem? Entrega: parecer
curto como seção nova em 7.11 e uma linha no `validation-log.md`.
