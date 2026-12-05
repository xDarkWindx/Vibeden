# Handoff: planejador

Atualizado: 2026-12-05 · `dev` no commit deste handoff (`12ae35d..b3e03a3` entregues)

## 1. Agora
- **`10.257` (`e0e456f..b3e03a3`):** implementados, verificados sem redundância e enviados ao revisor:
  - `BW3-D1` (`12ae35d`): contadores por núcleo alinhados em `Bw3SelfCounters::CoreSlot` + guarda `SessionBw3SelfActive()` em `gpu.cpp`.
  - `P2-A-D1/D2` (`b7426b0`): atalho de alinhamento preguiçoso em `BindHostGraphicsUniformBuffer`, `UniformKeepPages` (`192`) separado de `UniformPoolPages` (`512`) e `UniformPoolState::VerifyEntryBytes`.
  - `P2-B` (`47f449d`, `b3e03a3`, fecha `P2-B-B1 (tardio)` e `P2-B-D1`): `ConfirmedGpuImages::Table` único sob `texture_cache.mutex`, `FormatMatchesForBlitLookup` exato no `Linear`, e `PendingTargetExclusions` em E (wildcards de escrita/imagem e opaco em blit); padrões `locked`, `on`, `on` intactos.
- **`10.242` / `10.246`:** **GR2** (`eb13ab2`, `c418544`) e **P0** (`fc32159..32dffa4`) liberados para medição no Windows.
- **Temas Qt (`ui/temas-v1` → `dev`, `932cc2f`):** aguardam validação no Windows (`windows-pending.md`).

## 2. Leia antes de agir
- `critical-path-study.md` 10.254 a 10.257, `plan.md`, `windows-pending.md`, `inbox/reviewer.md`.

## 3. Validação e passagens em aberto
- Revisor: revisão de diff de `12ae35d..b3e03a3` (`inbox/reviewer.md`; `critical-path-study.md` 10.257).
- Windows (`windows-pending.md`): GR2, P0 + HT3, `EXACT_FLUSH_256`, Ocarina `SAMPLES_UNIFORM_ALIGN + F1 + Q1`, BW3 `12ae35d`, P2-A `b7426b0`, P2-B `b3e03a3` (`proven-verify` / `P2-B-D2`).

## 5. Armadilhas desta tarefa
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Não usar `std::atomic_thread_fence` cru sob `-fsanitize=thread` (GCC `-Werror=tsan`): usar `fence_stand_in` sob `__SANITIZE_THREAD__`.
- Não subir `RingCapacity > 64` nem usar `slots`/`signals`/`emit` em headers alcançáveis do Qt.
