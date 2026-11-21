# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Analisada e guardada a rodada A/B `824fb44e` vs `970b7807` (`docs/logs/2026-11-21-ab-semana-824fb44/`: 5 partidas, 2 perfis de CPU sem stats, 3 capturas) em **`docs/critical-path-study.md`** (sem teto de tamanho):
  1. **Por que Base+`pin` (`824fb44e`) deu 22,6–24 FPS vs 21,5–22 FPS em `970b7807`:** `970b7807` rodava com `gpu_written_lists=off` (sem folhagem, 2.866 draws/f, 0 `Finish`/s). `824fb44e` cortou `4,1 ms/f` da trás (`37,5 → 33,4 ms`) e `15,3 ms/f` de espera de dreno da frente (`30,6 → 15,3 ms/f`), pagando os `~3,9 ms/f` do `gpu_written_lists=cut` (+36 draws/f) com +1,1 a +2,0 FPS líquidos.
  2. **Por que `guest_counter_read=inline` deu 0 FPS:** `CPUCore_0` está fora do caminho crítico (frente espera 0,0 ms/f); eliminar os 5,88M/s `GetCNTPCT` (`7,2 ms/f`) só fez o spin-wait do jogo girar 17% mais rápido (`slow reads` 5,5M → 6,46M/s).
  3. **Por que o Combo (`render_thread=on`) deu 20–21,3 FPS:** `R` já faz o quadro todo em **17,0 ms** (igual aos 16,7 ms do Fritchii v6.2 a 55 FPS!), mas a divisão adiciona **+10,75 ms/f** de imposto (`CaptureHandles` 1,78, `Fill`/`Pack` 2,24, `ApplyViewUpdate` 1,14, `NoteRenderTargets` 1,23) e `E` para **228 vezes/quadro** esperando `R` (`6,43 ms/f` em `Park`: `query+slot` 3,46, `WFI` 1,48, `mesh` 1,42).
  4. **Validações fechadas no Windows (`103343`, `103534`, `103726`):** `LW-2` (`gpu_list_reads=verify`: 0 divergências em 1.130/s, mas 47–63% das páginas sofrem fallback por escrita de CPU na mesma página de 4 KiB), `BC-G1`/`BC-S1` (`geometry_bind_memo=verify`: 0 divergências), `PD2-E5-I2` (`memory invalidate` 1.920/s → 9–14/s), `L4-0`/`L4-1` (`samples seals` 0, `samples room` 1.885 → 796/s).
- Próximo passo: após parecer do revisor sobre `138fc340..648b357c`, fechar o desenho do **Bloco Crítico 1** (`PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) conforme `critical-path-study.md` 6.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `critical-path-study.md` 1 a 6: grafo (DAG) do caminho crítico e árvore determinística de Gargalos 1 → 2 → 3 → 4.
- `draw-path-plan.md` 32.52–32.57 e `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Diffs de 2026-11-21 (`AUD-B1` + `AUD-D1`..`D7` em `32.55` e Lote 4 `L4-0` + `L4-1` em `32.56`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
