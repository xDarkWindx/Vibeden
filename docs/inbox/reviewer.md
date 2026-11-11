# Pedido em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo.

**Diff do passo 1 de 7.11 (contrato).** Commits `4b08e36..82db15b` (base do prompt `da18b12`; o `2d503e0` é só a caixa
do codador). Desenho fechado: `docs/gpu-contract-inventory.md` 7.11.12, com o oráculo de 7.11.7 e a propriedade 5 de
7.11.9; decisões de "aproveitar a obra" em 7.11.11. Relato: 7.11.13. Pergunta: o diff é fiel a 7.11.12, inclusive aos
quatro pontos marcados no fim dele (reserva e lifetime entre `RefreshContents` e o runtime; `TryCreateDedicatedImage`;
tick tomado depois da cópia; imagem BC sem view de storage), e às deixas descartadas ou adiadas em 7.11.11? Harness e
mutações já rodaram (7.11.13 e `validation-log.md`): confira as contagens, não repita sem motivo. Entrega: parecer como
seção nova em 7.11 e uma linha no `validation-log.md`.
