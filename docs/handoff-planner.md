# Handoff: planejador

Atualizado: 2026-12-04 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`9f3f80ea` (`a9fad6b`, 21 partidas, `10.230`):** D1-B1 zerou corridas de `Gather` em pouso (`0/0` FE e Ocarina); GR2 (`#09`/`#10`) armou imagens, com 0 leituras de imagem registradas. BW3 (`#11`, 75,3% elegíveis) e UB2 slot (`#12`/`#13`, 11,9M) ficaram com `0` `disagree`; `EDEN_UNIFORM_POOL_HASH` descartado (`< 1 ms`); HT3 `staged` recusou 100% no FE (`27/s`); Ocarina teve dois ganhos ortogonais em queries (`#18` `SAMPLES_UNIFORM_ALIGN` `−1,0 ms`, `#20` `fence+none` `−1,2 ms`).
- **Parecer 10.233.** GR2 precisa provar conclusão de leitura de imagem e resolver o modo efetivo por backend. BW3 precisa manter fallback no dono Vulkan e proteger a escrita até sua publicação.

## 2. Leia antes de agir
- `critical-path-study.md` 10.230 a 10.232, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Revisor: próximos deltas de GR2 e BW3. Remoção do hash e diagnóstico HT3 aprovados. Flush de 256 B liberado para medida.
- Windows: HT3 diag no FE, `EDEN_EXACT_FLUSH_256=1`, A/B alternado/empilhado de `SAMPLES_UNIFORM_ALIGN + F1 + Q1` no Ocarina e conferência visual de `a9fad6b`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes **apenas** no código tocado; pré-revisão inclui `stats_sites.py --check`.
