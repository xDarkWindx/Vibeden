# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos; conferir sempre regressão no caminho quente. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás. **Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes apenas no código tocado.**

**Entregue pós-`9f3f80ea` (`8917577..c1e75af`):** remoção `EDEN_UNIFORM_POOL_HASH`, diagnóstico de recusa HT3 (`[HandleTableStaged]`) e experimento `EDEN_EXACT_FLUSH_256=1`.

**Aguardando parecer do revisor (`inbox/reviewer.md`) antes de codar:** `GR2` (`guest_read_protection=owner`, `10.231`) e `BW3` (`cpu_write_buffer_notice=self`, `10.232`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

