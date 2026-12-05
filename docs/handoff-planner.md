# Handoff: planejador

Atualizado: 2026-12-05 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`10.242` / `10.246`:** **GR2** (`eb13ab2`, `c418544`) e **P0** (`fc32159..32dffa4`) **aprovados no diff** para medição no Windows; **BW3-B1** (`10.243`) **aprovado para implementação** (manter escopo original de núcleos convidados de `10.232`, `10.246` `[D]`).
- **`10.247` (P2):** delta curto fechando os dois `[B]` de `10.246` enviado à re-revisão (P2-A mantém `UpdateUniformBuffers` resolvendo `binding.buffer_id` e cai fielmente no caminho original após revogação no mesmo draw; P2-B restringe promoção a subconjunto UNORM 1:1 `SrcCopy`/`Point` 1× com páginas disjuntas, fecha alias de backing via `CopyImageToBuffer→CopyBufferToImage` e valida bytes+bordas em `force-verify` separando blits já acelerados).

## 2. Leia antes de agir
- `critical-path-study.md` 10.242 a 10.247, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Revisor: re-revisão do delta curto de P2 (`10.247`).
- Codador (aguarda "vai" do usuário): implementação de BW3 (`cpu_write_buffer_notice=self`, `10.232`–`10.243`, `10.246`).
- Windows (já liberado): A/B opt-in do GR2, HT3 com o P0 (`MaxBytes=256 KiB`, `BANK_SIZE=4096`), `EDEN_EXACT_FLUSH_256=1`, A/B empilhado `SAMPLES_UNIFORM_ALIGN + F1 + Q1` e conferência visual de `a9fad6b`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes **apenas** no código tocado; pré-revisão inclui `stats_sites.py --check`.
- Não subir `RingCapacity > 64` (piorou FE em `exp/perf-overnight`) nem usar `slots`/`signals`/`emit` em headers alcançáveis do Qt.
