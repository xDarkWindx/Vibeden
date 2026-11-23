# Handoff: planejador

Atualizado: 2026-11-23 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Regras (`5c61ed2f`; `AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Estudo 2 (`critical-path-study.md` 8) é o rumo:** o trabalho do E (23,3 ms) já é o quadro das referências de uma
  thread de trás; a distância é tempo morto. Kernel, Combo: de 11,55 ms de fome do E, 5,62 com a F na espera forçada de
  fence e 3,93 no driver. Base: 121 drenos por quadro (passo travado) e fence 5,0 ms.
- **Plano SL-0 a SL-6 (8.6).** Com o codador: SL-1 (Frente por evento) e SL-2 (liberação atrás do fence, sem espera
  forçada; teto medido 3,5 ms Base, 5 ms Combo). XP-4 lido (32.148): as duas ideias de reaproveitamento caíram; `keep` sem ganho, fora dos perfis.
- **Lote XP (32.145, 32.146):** `direct` e `posted` `retirado`; camada 2 fica atrás de `render_thread=on` (38,2 ms).
- **Memória de vídeo: resolvida no `dev` (7.10.47).** Antes do `main`: VM-1-D2 e imagem.
- **Etapa 1 do `32.115`** (divergência `094916`): aberta, com o usuário; barra o SL-5 (listas).
- Próxima ação: ler a entrega de SL-1 e SL-2, montar as partidas (Base e Combo, com e sem as duas políticas) e
  escrever "previsto X, medido Y" em 8.6. Depois SL-3 (latch e igualdade), que é pequeno.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `critical-path-study.md` 8; `draw-path-plan.md` 32.136, 32.145 e 32.146; `PlanoCompartilhado.md` (Extra, Argon).
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: SL-1 e SL-2, depois VM-1-D2 (`inbox/coder.md`).
- Para revisor: nada (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
