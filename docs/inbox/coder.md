# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos; conferir sempre regressão no caminho quente. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás. **Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes apenas no código tocado.**

**Entregue pós-`9f3f80ea` (`8917577..c1e75af`):** remoção `EDEN_UNIFORM_POOL_HASH`, diagnóstico de recusa HT3 (`[HandleTableStaged]`) e experimento `EDEN_EXACT_FLUSH_256=1`.

**GR2 em implementação** pelos desenhos `10.231`+`10.234`+`10.237` (aprovado em `10.239`). **BW3** aguarda parecer sobre `10.240` (`BW3-B1` nas entradas públicas da GPUBack).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

