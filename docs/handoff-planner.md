# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Regras (`5c61ed2f`; `AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Rodada do lote XP lida (`draw-path-plan.md` 32.145):** `acquire_answer=direct` `retirado` (+15 ms, imagem errada);
  camada 2 (XP-3) fica atrás de `render_thread=on` (Combo 40,7 → 38,2 ms; Base 35,3 ms); `posted` espera uma partida
  só dele. A forma da referência não cabe numa política (mecanismo maior no `xFritchx`).
- **XP-4, com o codador:** dois contadores de teto (draws com estado resolvido repetido; command lists repetidas).
  Mecanismo só com teto de 70% ou mais. Ideia 3 (gravação Vulkan em paralelo) fica para depois.
- **Etapa 0 (32.119 §1):** 37,5 → 26,9 → 18,6 ms; o piso é a Frente.
- **Memória de vídeo: resolvida no `dev` (7.10.47).** Antes do `main`: VM-1-D2 e imagem.
- **Etapa 1 do `32.115`**: segue aberta, com o usuário.
- Próxima ação: ler a entrega do XP-4 e montar a partida com stats; ler a partida do `posted`.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116, 32.119, 32.136, 32.139 e 32.140; `PlanoCompartilhado.md`, seção "Vetor".
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: retirada do XP-2 e XP-4, depois VM-1-D2 (`inbox/coder.md`).
- Para revisor: nada (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
