# Handoff: planejador

Atualizado: 2026-12-05 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`10.242` / `10.246` / `10.248`:** **GR2** (`eb13ab2`, `c418544`) e **P0** (`fc32159..32dffa4`) **aprovados no diff** para medição no Windows; **BW3-B1** (`10.243`) e **P2-A** (`10.247`: `UniformPool` + `NativeRootTables`) **aprovados para implementação** (em BW3 manter escopo de núcleos convidados de `10.232`, `10.246` `[D]`).
- **`10.249` (P2-B):** delta curto fechando `10.248` enviado à re-revisão: zero promoção de cópias de software; `posted_blit=proven-verify|proven` (padrão `on`) posta somente blits já acelerados provados em E via `PostedGpuTargetTable` (1×, base `{0,0}` exata) + `gpu_modified_revoke_epoch` + evicção por sobreposição.

## 2. Leia antes de agir
- `critical-path-study.md` 10.242 a 10.249, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Revisor: re-revisão do delta curto de P2-B (`10.249`).
- Codador (aguarda "vai" do usuário): implementação de **BW3** (`10.232`–`10.246`) e **P2-A** (`10.245`, `10.247`, `10.248`).
- Windows (já liberado): A/B opt-in do GR2, HT3 com o P0 (`MaxBytes=256 KiB`, `BANK_SIZE=4096`), `EDEN_EXACT_FLUSH_256=1`, A/B empilhado `SAMPLES_UNIFORM_ALIGN + F1 + Q1` e conferência visual de `a9fad6b`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes **apenas** no código tocado; pré-revisão inclui `stats_sites.py --check`.
- Não subir `RingCapacity > 64` (piorou FE em `exp/perf-overnight`) nem usar `slots`/`signals`/`emit` em headers alcançáveis do Qt.
