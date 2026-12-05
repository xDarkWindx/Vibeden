# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos; conferir sempre regressão no caminho quente. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás. **Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes apenas no código tocado.**

**Lote atual pós-`9f3f80ea` (`10.230`):**
1. Limpeza: remover experimento descartado `EDEN_UNIFORM_POOL_HASH` (`vk_buffer_cache.h`, `docs/env-switches.md`).
2. Diagnóstico HT3 (`10.226`): contar recusas de `handle_table_read=staged` por motivo (`single_record`, `span > 64 KiB` + `max_span`, `max_copies`, `max_bytes`, `no_buffer`, `staged_draws`), custo zero em `lend`.
3. Experimento (`10.226`, `AGENTS.md` 4.1): `EDEN_EXACT_FLUSH_256=1` (desligado por padrão, compara integral até 256 B em `verify`, conta parcela `(64, 256]` vs `> 256` B).
4. **Aguardando parecer do revisor (`inbox/reviewer.md`):** `GR2` (`10.231`) e `BW3` (`10.232`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.
