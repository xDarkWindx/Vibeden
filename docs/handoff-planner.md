# Handoff: planejador

Atualizado: 2026-12-05 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`10.242`:** **GR2** (`eb13ab2`, `c418544`) **aprovado no diff** para A/B opt-in no Windows.
- **`10.246`:** BW3-B1 aprovado para implementação com o teste do reset de terreno. P0 aprovado no diff para medição no Windows.
- **`10.246` (P2):** fechar a saída do pool se a entrada perder validade no mesmo draw e preservar a cópia em software onde o blit não prova equivalência.

## 2. Leia antes de agir
- `critical-path-study.md` 10.240 a 10.246, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Planejador: delta de P2 pelos dois bloqueios de 10.246.
- Codador: BW3 conforme 10.243 e parecer 10.246.
- Windows (já liberado): A/B opt-in do GR2, HT3 com o P0, `EDEN_EXACT_FLUSH_256=1`, A/B empilhado `SAMPLES_UNIFORM_ALIGN + F1 + Q1` e conferência visual de `a9fad6b`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes **apenas** no código tocado; pré-revisão inclui `stats_sites.py --check`.
- Não subir `RingCapacity > 64` (piorou FE em `exp/perf-overnight`) nem usar `slots`/`signals`/`emit` em headers alcançáveis do Qt.

