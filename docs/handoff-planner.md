# Handoff: planejador

Atualizado: 2026-12-05 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`10.242`:** **GR2** (`eb13ab2`, `c418544`) **aprovado no diff** para A/B opt-in no Windows.
- **`10.243`:** delta curto **BW3-B1** fechado (guarda `!OnRender()` em `AccelerateInlineToMemory` p/ reset de terreno no render + `claim_rings` SPSC 16 + casos de teste) e enviado à re-revisão.
- **`10.244` (P0):** entregue e pré-revisado em `fc32159` (`HandleTableStaging::MaxBytes=256 KiB`), `83daebe` (`SamplesQueryBank::BANK_SIZE=4096`) e `32dffa4` (`ExternalUniformPageQueue` 256 slots + bitmask `4×u64` `seq_cst` + skip de estágios vazios); `276` asserções (`-O2`/`ASan+UBSan`/`TSan`), `5/5` mutantes `eupq-*`, `msvc-check` `6/6` (`0` achados), enviado à revisão de diff.
- **`10.245` (P2):** desenho curto de contrato enviado à revisão (`UniformPool` persistente entre ticks + `NativeRootTables` com `owner` + `posted_blit=force-verify|force`, padrões intactos). Achados da bateria noturna `exp/perf-overnight` registrados em `findings.md`.

## 2. Leia antes de agir
- `critical-path-study.md` 10.240 a 10.245, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Revisor: fechamento `BW3-B1` (`10.243`), diff P0 (`fc32159..32dffa4`, `10.244`) e desenho P2 (`10.245`).
- Windows (já liberado): A/B opt-in **GR2** (`guest_read_protection=owner`), HT3 (`handle_table_read=staged` + `MaxBytes=256 KiB` após parecer P0), `EDEN_EXACT_FLUSH_256=1`, A/B empilhado `SAMPLES_UNIFORM_ALIGN + F1 + Q1` no Ocarina e conferência visual de `a9fad6b`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes **apenas** no código tocado; pré-revisão inclui `stats_sites.py --check`.
- Não subir `RingCapacity > 64` (piorou FE em `exp/perf-overnight`) nem usar `slots`/`signals`/`emit` em headers alcançáveis do Qt.

