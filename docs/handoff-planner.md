# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Revisor aprovou o diff do **Lote 3 completo** (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`) e o **núcleo puro de `LW-2`** em `32.45` (`7ab233a0`, 0 `[B]`, 4 `[D]`: `LW3-D1` separar contadores de storage no `BC-S1`, `LW3-D2` doc de `geometry_bind_memo` em `env-switches.md`/`policy_registry.h`, `LW3-D3` liberar `retired` no `Clear`/destrutor do `BufferCache` na integração de `LW-2`, `LW3-D4` consertar `cache_hooks.cpp` antes da integração de `LW-2`).
- Todas as 4 deixas aceitas e incorporadas em `docs/inbox/coder.md` (3 commits: `cache_hooks.cpp`, `LW3-D1`+`LW3-D2`, e integração de `LW-2` passo (a) com `LW3-D3`), e critérios do Lote 3 registrados em `docs/windows-pending.md` (Base+`pin`: back ≤ 32,2 ms; combo: `memory invalidate` < 500/s).
- Próximo passo: codador entrega `cache_hooks.cpp` + `LW3-D1`/`D2` + integração de `LW-2` passo (a); Windows pode compilar e medir o Lote 3 já (`7ab233a0`) ou junto com `LW-2` assim que a integração entrar.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.42–32.45: `LW-2` passo (a) e parecer `32.45` do Lote 3.
- `inbox/coder.md` e `windows-pending.md`: fila do codador e critérios do Windows.

## 3. Aguardando validação
`windows-pending.md`: **Lote 3 aprovado (`7ab233a0`)** (Base+`pin` ≤ 32,2 ms, combo `memory invalidate` < 500/s); spans `112520` vs `112720`; FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **`cache_hooks.cpp` (`LW3-D4`) + `LW3-D1`/`D2` (`BC-S1` contadores/doc) + integração de `LW-2` passo (a) (`LW3-D3`)** · `inbox/coder.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
