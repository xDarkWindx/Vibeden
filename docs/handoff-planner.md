# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Regras relaxadas (`5c61ed2f`; `AGENTS.md` 4.1 e 5.2; `history/agents-record.md` 5):** desempenho começa por
  experimento desligado por padrão, sem desenho nem revisão prévia; o rigor entra na promoção; [B] pede o caminho até
  o efeito. Não abrir rodada de desenho de desempenho sem medida de ganho.
- **Lote XP (`draw-path-plan.md` 32.140), com o codador:** XP-1 `native_acquire_fences=posted`, XP-2
  `acquire_answer=direct`, XP-3 camada 2 (C2-1 a C2-5 com `render_thread=on`). Previsto para o conjunto (hipótese):
  Combo de 39,5 para 27 a 31 ms. Medem-se juntos primeiro, separados depois.
- **Etapa 0 (32.119 §1):** 37,5 → 26,9 → 18,6 ms; o piso é a Frente. SP-T `retirado` (32.131).
- **Memória de vídeo: resolvida no `dev` (7.10.47)** com `collector_reach=skip-free`. Antes do `main`: VM-1-D2 e imagem.
- **Etapa 1 do `32.115`** (divergência `094916` em `gpu_list_reads=verify`): segue aberta, com o usuário.
- Próxima ação: ler a entrega de XP-1 e XP-2, montar o quadro de comandos das quatro partidas e ler a rodada. Com
  ganho: promoção (desenho curto, testes, revisor). Depois: listas sem leitura de volta (1C de 32.116) como XP-4; a
  cauda andando tem pista: `OnCPUWrite` 7,9 ms por quadro.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116, 32.119, 32.136, 32.139 e 32.140; `PlanoCompartilhado.md`, seção "Vetor".
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: lote XP, depois VM-1-D2 (`inbox/coder.md`).
- Para revisor: nada (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
