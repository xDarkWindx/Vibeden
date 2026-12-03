# Pedido em aberto ao revisor

Pareceres anteriores em `critical-path-study.md` 10.159, 10.165, 10.166, 10.177, 10.183, 10.186, 10.188 e 10.190.
`DC3-F2` (`10.190` aprovado) foi despachado ao codador; `U4` padrão fica aguardando revisão do diff e o re-par de cauda no Ocarina.

**Em revisão final (3 deltas localizados, planejador 2026-12-03, `critical-path-study.md` 10.191):**
1. **`FN2F1-B1` (`10.191` §1):** `SyncRequests::TryPushFireAndForget` usa o mesmo enfileiramento numerado (`++last_fence`) sob `mutex` e só descarta o ID retornado (preserva 100% a identidade dos waiters); `PopOrWakeWait` devolvendo `Woken` despacha `TickWork` direto sem rechecar `HasAuxWake()`; no ramo suspenso, a checagem de `HasAuxWake()` ocorre **depois** de `FrontWake::Arm()`.
2. **`GR1F1-B1` (`10.191` §2):** remove o bypass `if (image.info.forced_flushed) return;` em `ArmImageReadTraps` (toda nova `MarkModification` `!was_modified` rearma e sobe geração), mantém desarme de imagens fechado em `GR1` (`verify` mede cobertura; teste integrado de `owner` com `forced_flushed` exigido antes de `GR2`), e corrige a nota de ordem de `DownloadMemory` (prova só após conclusão bem-sucedida ainda sob `texture_cache.mutex`).
3. **`UB2-B2` + `[D]` (`10.191` §3):** `NoteMappedGuestWriteChecked` retorna `bool` (falha se qualquer segmento não traduzir) e `RenderPages::GuardStable(gen_before, gen_after)` envolve **tanto** `SwizzleImage` quanto `NoteMappedGuestWriteChecked` (caindo em `note_epoch()` se instável ou incompleto); `external_write_pub_serial` removido do braço normal (`on`/`pool` = **0 escritas compartilhadas** no descarte pelo filtro) e restrito ao `verify`/`pool-verify` apenas para escritas que cruzam o filtro/página.

**Aguardando diffs da fila despachada:** retirada UB0, ordem Dekker `page_ledger.h`, `DC3-F2`, `BW-F1` em `verify` e `HT3` (`staged`, `10.183` §2).
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
