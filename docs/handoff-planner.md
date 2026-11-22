# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **SP (`draw-path-plan.md` 32.116 a 32.119):** o parecer 32.117 bloqueou o desenho (SP-B1 a SP-B4, aceitos). 1A
  (entrega ordenada) e 1B (acquire respondido pelo E) estão `parado`. O delta 32.119 propõe o **SP-T**: a espera
  forçada do acquire vira tíquete (`native_acquire_fences=ticket`, mitigação declarada; teto 3,5 ms na Base). Com o
  revisor (`inbox/reviewer.md`).
- **Etapa 0 lida (32.119, seção 1):** 37,5 ms → 26,9 (E sem gravar draw) → 18,6 (piso: a Frente). Teto das listas ~2 ms.
- **VM-0 (`gpu-contract-inventory.md` 7.10.38):** medida da composição da memória de vídeo, com o codador
  (`inbox/coder.md`). A partida andando `165700` foi de 5,4 a 10,7 GB em 68 s.
- **Etapa 1 do `32.115`** (divergência `094916` em `gpu_list_reads=verify`): segue aberta, com o usuário.
- Próxima ação: ler o parecer do delta e fechar o desenho do SP-T (modelo 4.5); abrir o desenho da camada 2 do SP
  (por que o E do Combo não cai: `TryPostDraw`, 39,7% das amostras em `100521`); ler a entrega da VM-0.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116, 32.117 e 32.119; `PlanoCompartilhado.md`, seção "Vetor".
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: VM-0 (`inbox/coder.md`).
- Para revisor: delta do desenho SP, seção 3 do 32.119 (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
