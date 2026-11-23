# Handoff: planejador

Atualizado: 2026-11-23 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Regras (`5c61ed2f`; `AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Estudo 2 (`critical-path-study.md` 8) é o rumo:** o trabalho do E (23,3 ms) já é o quadro das referências de uma
  thread de trás; a distância é tempo morto (fence forçado, listas, passo travado).
- **No `dev`, desligados, sem medida:** SL-1 `front_wake=event`, SL-2 `release_landing=fenced` (32.149), SL-3
  `acquire_equal=latched` (32.150), SL-4 `front_release_notes=all` (32.152), SL-5 `gpu_written_lists=indirect`, só a
  parte de compute (32.153). Feitos por subagentes na noite de 2026-11-23, juntos e conferidos na nuvem pelo planejador.
- **Falta a rodada do Windows (32.153):** é a primeira compilação completa; se o build quebrar, corrigir primeiro.
- **Caíram (32.145 a 32.148):** `posted`, `direct`, reaproveitar draw, cache de listas; `keep` sem ganho.
- **Memória de vídeo:** resolvida no `dev` (7.10.47); VM-1-D2 entregue (7.10.48); falta a partida por modo.
- **Etapa 1 do `32.115`** (divergência `094916`): aberta, com o usuário.
- Próxima ação: ler a rodada SL, escrever "previsto X, medido Y" em `critical-path-study.md` 8.6, promover ou apagar
  cada política; depois o tipo draw do SL-5.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `critical-path-study.md` 8; `draw-path-plan.md` 32.136, 32.145 e 32.146; `PlanoCompartilhado.md` (Extra, Argon).
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: nada (`inbox/coder.md`).
- Para revisor: nada (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
