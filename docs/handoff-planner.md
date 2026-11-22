# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **SP, pipeline sem parada global (`draw-path-plan.md` 32.116):** `em desenho`, com o revisor (`inbox/reviewer.md`). Duas
  grandezas de saída por build: fome do E e maior estágio, em ms por quadro. Camada 1: entrega ordenada (1A), acquire
  respondido pelo E com latch (1B), listas sem leitura de volta (1C, se o teto pagar). Camada 2: o corte E/R.
- **Etapa 0 do SP com o usuário:** 4 partidas sem código (perfis na tabela do 32.116), 2 opcionais; os controles
  são `095412` (Base) e `095246` (Combo), já arquivadas.
- **Etapa 1 do `32.115` (divergência `094916` em `gpu_list_reads=verify`):** segue aberta; controle seguro
  `gpu_written_lists=cut,gpu_list_reads=entry`.
- Próxima ação: ler o parecer, fechar o desenho de 1A e 1B (4.5 do modelo) e escrever o pedido ao codador; ler a
  Etapa 0 com o `perf_report` e anotar "previsto X, medido Y" no 32.116.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116 e `PlanoCompartilhado.md`, seção "Vetor" (evidência e discordâncias).
- `docs/logs/2026-11-22-blocos1-4-99a68c0/` e `windows-pending.md`.

## 3. Aguardando validação
`windows-pending.md`: SP Etapa 0; Etapa 1 e Etapa 2 do `32.115`; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: nenhum (`inbox/coder.md` espera o desenho fechado de SP 1A e 1B).
- Para revisor: desenho SP, rascunho 32.116 (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
