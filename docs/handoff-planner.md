# Handoff: planejador

Atualizado: 2026-12-05 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`10.242` / `10.246`:** **GR2** (`eb13ab2`, `c418544`) e **P0** (`fc32159..32dffa4`) **aprovados no diff** e prontos para medição no Windows.
- **`10.252` (BW3) + `10.253` (P2-A):** implementados, pré-revisados e enviados à revisão de diff em `94a848a`+`155d140` (`cpu_write_buffer_notice=self`, `-O2` 3/5304 asserções) e `d8bcc40` (`UniformPool` persistente entre ticks + `NativeRootTables`, `-O2` 4/93 asserções; mutantes e `msvc-check` pulados por instrução direta do usuário).
- **`10.251` (P2-B):** fechado sobre `10.250` (`ConfirmedGpuImages` publicado exclusivamente pelo `TextureCache` após `GpuModified` na imagem única resolvida, revogação seletiva por faixa/imagem e separação de `proven_revoked_during_catchup`) e enviado à re-revisão.

## 2. Leia antes de agir
- `critical-path-study.md` 10.246 a 10.253, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Revisor: revisão dos diffs de **BW3** (`94a848a`, `155d140`, `10.252`) e **P2-A** (`d8bcc40`, `10.253`), e re-revisão do fechamento de **P2-B** (`10.251`).
- Windows: A/B opt-in do GR2, P0 + HT3 (`MaxBytes=256 KiB`, `BANK_SIZE=4096`), `EDEN_EXACT_FLUSH_256=1`, A/B empilhado `SAMPLES_UNIFORM_ALIGN + F1 + Q1` no Ocarina (e BW3 + P2-A assim que passarem no diff).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Não subir `RingCapacity > 64` (piorou FE em `exp/perf-overnight`) nem usar `slots`/`signals`/`emit` em headers alcançáveis do Qt.

