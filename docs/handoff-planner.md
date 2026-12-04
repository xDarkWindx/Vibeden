# Handoff: planejador

Atualizado: 2026-12-04 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **D1-B1:** aprovado no diff em 10.225. Conferir integridade e custo da espera entre GPUBack e núcleos convidados no Windows.
- **Windows:** `6419ecd0` rodou 17 partidas em `0eaab5bb`. GR1 passou em buffers e falta textura. UB2 passou em pool-verify, com verificação por slot pendente. Hash em experiência.

## 2. Leia antes de agir
- `critical-path-study.md` 10.225 e 10.222, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Auditoria 10.226: correções entregues (`6dd9ce3`..`7d9a21e`: inline descontínuo, queries `SimpleStreamer`/16 B/`SemiFlush`, `scratch_buffers[5]`), aguardando revisão e build no Windows. No FE, medir o caminho staged antes de alterar seus limites.
- DMA esparso e aviso QMD aprovados no diff para os casos de 10.223. GR2 e BW3 aguardam teste integrado.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

