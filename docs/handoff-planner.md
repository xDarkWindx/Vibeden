# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **SP-T `retirado` (`draw-path-plan.md` 32.131):** cinco pareceres mostraram que, com as guardas de leitura e de
  publicação, o E não recebe trabalho antes da entrega; a partida `181128` mediu fatia de 0,05 ms por quadro. A espera
  forçada custa 5,1 ms por quadro; a medida NAF-M (32.131) foi entregue (32.133).
- **SP 1A e 1B** `parado` (SP-B1 a SP-B4, 32.117). **Etapa 0 lida (32.119 §1):** 37,5 → 26,9 → 18,6 ms.
- **Memória de vídeo (`gpu-contract-inventory.md` 7.10.43):** quem cresce andando é `BadOverlap`. VM-1 entregue
  (contador e `collector_reach`, padrão `skip-free`); NAF-M entregue (32.133). Faltam as duas partidas do
  `windows-pending.md` e a revisão dos diffs. A SP-T-M sai do código (32.134), com o VM-0-D5, pelo codador.
- **Etapa 1 do `32.115`** (divergência `094916` em `gpu_list_reads=verify`): segue aberta, com o usuário.
- **Camada 2 (`draw-path-plan.md` 32.135):** rascunho escrito (C2-1 a C2-5 e a medida C2-M); previsão: Combo de 39,5
  para 33 a 35 ms. Vai ao revisor depois dos diffs em fila.
- Próxima ação: ler as duas partidas (VM-1, NAF-M) quando chegarem; ler o parecer da camada 2 e fechar o lote C2-1 a
  C2-3; decidir a espera forçada pela NAF-M.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116 a 32.135; `PlanoCompartilhado.md`, seção "Vetor".
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: VM-0-D5 e retirada da SP-T-M (`inbox/coder.md`).
- Para revisor: diffs do VM-1 e da NAF-M (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
