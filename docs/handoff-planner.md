# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **SP-T `retirado` (`draw-path-plan.md` 32.131):** cinco pareceres mostraram que, com as guardas de leitura e de
  publicação, o E não recebe trabalho antes da entrega; a partida `181128` mediu fatia de 0,05 ms por quadro. A espera
  forçada custa 5,1 ms por quadro; a medida NAF-M (32.131) foi entregue (32.133).
- **SP 1A e 1B** `parado` (SP-B1 a SP-B4, 32.117). **Etapa 0 lida (32.119 §1):** 37,5 → 26,9 → 18,6 ms.
- **Memória de vídeo: resolvida no `dev`, medido num par (7.10.47).** `collector_reach=skip-free` segura o cache em 5,1
  a 6,1 GB andando; `legacy` vai a 10,5 GB. O quadro não mudou. Antes do `main`: VM-1-D2 (custo da passada) e imagem.
- **Espera forçada (32.139):** 0,99 ms por espera, toda de fences reais já na fila (marcador sempre stub; cauda de
  1 µs). A hipótese do lote novo caiu. Falta a partida com a linha D5 (o que cada espera entrega).
- **Etapa 1 do `32.115`** (divergência `094916` em `gpu_list_reads=verify`): segue aberta, com o usuário.
- **Camada 2 (`draw-path-plan.md` 32.136):** rascunho escrito (C2-1 a C2-5 e a medida C2-M); previsão: Combo de 39,5
  para 33 a 35 ms. Com o revisor.
- Próxima ação: ler o parecer da camada 2 (32.136) e fechar o lote C2-1 a C2-3; ler a partida da linha D5 e decidir
  se cabe a regra "não esperar sem download pendente"; a cauda andando tem pista nova: `OnCPUWrite` 7,9 ms por quadro.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116 a 32.139; `PlanoCompartilhado.md`, seção "Vetor".
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: VM-1-D2 e NAF-M-D1, só para fechar os diffs (`inbox/coder.md`).
- Para revisor: desenho da camada 2, 32.136 (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
