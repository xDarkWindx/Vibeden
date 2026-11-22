# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **SP-T (retomado pelo usuário):** SP-T-B2 fechado; o parecer 32.125 abriu SP-T-B1 (macro e lista leem memória
  viva com o prefixo aberto). Delta 32.129 com o revisor (adota a forma do parecer 32.128; com a guarda de publicação o ganho provável é perto de zero; triagem pela SP-T-M: abaixo de 1,0 ms, retira). A medida SP-T-M foi entregue (32.126, linha
  `Forced fence wait slice`): é teto da fatia; falta a partida.
- **SP 1A e 1B** `parado` (SP-B1 a SP-B4, 32.117). **Etapa 0 lida (32.119 §1):** 37,5 → 26,9 → 18,6 ms.
- **VM-0 (`gpu-contract-inventory.md` 7.10.38 a 7.10.42):** D3 bloqueado em 7.10.41 (aceito); delta VM-0-D4 entregue (era com o
  codador. A partida andando sai no mesmo build da SP-T-M.
- **Etapa 1 do `32.115`** (divergência `094916` em `gpu_list_reads=verify`): segue aberta, com o usuário.
- Próxima ação: **desenho da camada 2 do SP** (por que o E do Combo não cai: `TryPostDraw`, 39,7% em `100521`;
  teto de 10,6 ms na Etapa 0); ler o VM-0-D3 e mandar ao revisor; pedir a SP-T-M.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116 a 32.129; `PlanoCompartilhado.md`, seção "Vetor".
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: delta do SP-T, 32.129 (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
