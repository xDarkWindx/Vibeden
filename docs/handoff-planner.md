# Handoff: planejador

Atualizado: 2026-12-04 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Rodada `9685fae` em `2b861547` analisada em 10.221. U4 segue sticky e HT3 segue lend.
- Seis diffs posteriores em revisão. D1-B1 aberto até prova dos valores finais com Gather. GR2 e BW3 aguardam os testes de integração.

## 2. Leia antes de agir
- `critical-path-study.md` 10.221 e 10.67, `plan.md`, `windows-pending.md`.

## 3. Aguardando validação
- Build com a leva de `0eaab5bb`. Roteiro em `windows-pending.md`.

## 4. Passagens em aberto
- Revisor com os seis diffs. Testador com a rodada dirigida. Codador atende ao parecer.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

