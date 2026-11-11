# Pedido em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` em `344d4d7`.

Papel: revisor. Peça: desenho novo, uma rodada.
Leia `AGENTS.md`, `docs/handoff-reviewer.md` 1 a 3 e, em `docs/gpu-contract-inventory.md`, 7.11.1 (rascunho), com 7.10.23 a
7.10.25 como medida do problema.
Referência: `Frizti/Fritchii`, tag `fritchii-v5.8.4` (`4f5c5314`): `bc_encoder.comp`, `BcEncoderPass`,
`TextureCacheRuntime::TranscodeAstcToBcn` e `WillUseGpuBcnTranscode`. Leia na tag, não no branch padrão.
Responda as três perguntas do fim de 7.11.1 e confira: o desenho serve à prioridade (o Ocarina roda sem travar e cabe em
8 GB), encaixa no caminho de envio do cache sem estrutura paralela, e o que ele deixa fora (BC1 por opacidade, caso AMD)
está bem delimitado.
Entrega: parecer como seção nova em 7.11, todos os [B] juntos, [D] rotuladas; linha no `validation-log.md`.
