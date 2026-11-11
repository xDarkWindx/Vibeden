# Pedido em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo.

Papel: revisor. Peça: delta de 7.11-B1 e B2 (desenho). Só os dois bloqueantes e o que a correção toca.
Leia, em `docs/gpu-contract-inventory.md`, 7.11.2 (seu parecer) e 7.11.3 (delta), com 7.11.1 como base.
Perguntas: (1) tirar a recusa AMD do passo 1, deixando o defeito do formato final BC como item próprio (7.11-D5,
preexistente com a recompressão ligada), fecha B1? (2) o oráculo por classes de bloco (constante representável exata;
tolerâncias por quantização e por amplitude; alfa de BC1 e BC3) fecha B2 sem esconder mutação?
As deixas D1 a D4 foram incorporadas em 7.11.3: não voltam, só diga se alguma ficou infiel.
Entrega: parecer curto como seção nova em 7.11; linha no `validation-log.md`.
