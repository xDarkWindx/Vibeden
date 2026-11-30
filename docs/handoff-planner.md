# Handoff: planejador

Atualizado: 2026-11-30 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Papel por ora (usuário, 2026-11-26):** orquestrador e pré-revisor. O Neon faz os desenhos; eu despacho subagentes
  para codificar (`AGENTS.md` 2), pré-reviso a entrega no código e no branch juntado, e passo ao revisor final.
- **Ordem** em `plan.md` 1. Duas chaves das notas de patch vão à promoção (desenho curto do Neon); três pequenas estão
  na rodada de grupo do testador (10.108). **Desserialização (10.123) passou à frente de tudo** (usuário, 2026-11-30): quatro fundações; o usuário pediu que o desenho seja meu, em pacotes para um supervisor e codadores baratos. **Moldura geral em 10.126**; leva 1 `entregue` (10.127, de outra sessão); **usuário: desserializar independente do ganho** (10.129). No `dev`, padrão no caminho de hoje: leva 1, T1, T2, N1, N2, B1, B2, F1, Q1, W1, E1 a E3 e os deltas de 10.135. Primeira rodada no Windows em 10.136 (contadores de zero em 0). **F1, Q1 e T2 aprovados no diff (10.137); B2 fatiado (B2a, 10.138), com o codador.** Padrões esperam as partidas de 10.138 (no T2 a cauda piorou em dois pares). Regras para todo consumidor (10.135): dono único; uma decisão que viaja. Regra do usuário: arquitetura boa não se descarta. Fila de desenho em 10.139; **unificação em rascunho (10.140)**, U1 com o codador; próximo: fence de verdade e dispatch postados.
- **Direção de longo prazo em medida** (`10.109`): o Fortune's Eden roda a praça do FE mais rápido sem thread de
  render. Pedidos: A/B `render_thread=off` × `on` e as chaves do binário deles. Só depois se decide o que portar.
- **Mod `60 FPS` do FE** entregue como dado (`tools/windows/mods/04007EF01F8AE000/`), taxa fixa; não rodou no jogo.
  Com ele ligado o FE ganha base nova. Taxa medida pelo emulador (como na origem) pediria um mecanismo geral
  dirigido por dado do mod: classe contrato, sem desenho.
- **`EDEN_SPECULATIVE_HANDLES=1`** (`afa2b149`, experimento 4.1): braço C do FE na rodada de grupo; teto direto ~0,5 ms.
  **Páginas voláteis:** modo 2 recuperou o quadro, sem ganho frente ao controle histórico (10.116). Três [B] em 10.113.
- **D1-B1** segue aberto (10.67). Defeito deduzido anotado: `nvmap.cpp` `PinHandle`, laço de despejo (lista vazia). `findings.md` no teto de 128 KiB: 193 linhas (64 KiB) só citam seção já no registro; movê-las para um registro do índice espera decisão do usuário. Referência clonada na sessão: `xFritchx` `15345d1`; `xLichx` não lido.

## 2. Leia antes de agir
- `critical-path-study.md` 10.140, 10.139 e 10.138 primeiro, depois 10.135 a 10.137 e 10.126; `plan.md`.

## 3. Aguardando validação
`windows-pending.md`: grupo das notas de patch, a render e o Fortune's Eden, mod `60 FPS`, D1, PGO, jogos secundários.

## 4. Passagens em aberto
- Testador: `handoff-tester.md` 1 e 1b. Revisor: `inbox/reviewer.md` (retirada das quatro chaves, mod `60 FPS`, páginas voláteis).
  Neon: desenho curto da promoção das duas chaves.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Ocarina: só se compara embaixo da sacada com embaixo da sacada (desde `191f87a1`). Conferir `BuildType` no `.info`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão.
- As referências ativas são só as últimas versões (`xFritchx` `main` / `fritchii-v6.5`, `xLichx` `nx2`; nunca `v5.8.4`), via `add_repo`.
- Não pedir bateria de abrir e fechar jogos (usuário, 2026-11-26): confere-se no log das partidas normais.
- Script de edição que pode falhar não se encadeia com `;` antes do commit: um passo por vez.
- Pré-revisão: rodar no branch juntado `stats_sites.py --check` além dos harnesses (o E2-2 passou com 1 problema).
- Subagente que adiciona mutante: o mutante não pode tirar o uso de um parâmetro (`-Werror`); conferir que compila.
