# Variáveis de ambiente que restaram

Desde 2026-11-03 o fork não segue mais upstream, e o código de diagnóstico da fase de bring-up foi removido
(capturas `EDEN_NATIVE_*`, traces, profilers, experimentos A/B). Ficaram só estas:

| Variável | Efeito |
| --- | --- |
| `EDEN_NO_HEAP_REUSE=1` | Desliga o reaproveitamento de bancos de texturas e dos descritores (para isolar textura errada). |
| `EDEN_TEXTURE_TABLE_STATS=1` | Loga a cada 4 s as estatísticas das tabelas de texturas e dos bancos. |
| `EDEN_BACK_THREAD_STATS=1/2` | Loga a cada 4 s onde a thread que prepara os draws gasta o tempo (trechos do `PrepareDraw`, descritores, esperas no scheduler, worker do Vulkan, locks dos caches, frente do split). `2` serializa os carimbos (`lfence`), para conferir um número decisivo. Custa ~1-2%: medir draws/s com ele desligado. Ver `docs/back-thread-split-plan.md`, fase 0. |
| `EDEN_CPU_WRITE_PAGES=N` | **Rejeitado** (deixa o jogo travado, "parece 10 FPS"; não usar). Experimento (padrão 1): as últimas N páginas (1-64) por núcleo em que uma escrita da CPU do jogo foi segurada são seguradas de novo sem consultar o buffer cache (hoje só a última), até as escritas seguradas desse núcleo serem aplicadas (início de cada command list ou fence); depois disso, cada página é consultada de novo. Menos idas ao lock dos caches; as escritas seguradas são aplicadas antes da próxima submissão, como já acontece. |
| `EDEN_INLINE_DEFER=1/2` | Experimento (desligado por padrão; vem do `EDEN_NX2_INLINE_DEFER` do PokeDinner): um upload inline que não precisa ir direto para o buffer (região sem dados escritos pela GPU) deixa para o próximo `FlushCaching` a invalidação dos caches de buffer e de shader (`1`, seguro) ou também a do cache de texturas (`2`, como no PokeDinner: uma leitura da CPU que baixa uma imagem escrita pela GPU antes do próximo `FlushCaching` desfaria a escrita). |
| `EDEN_FLUSH_DRAWS=N` | Período de envio do trabalho à GPU real, em draws (32 a 1048576, múltiplo de 32). **Padrão: 128 nos títulos do Switch 2** (desktop; de 226162edf do PokeDinner), ~4128 nos outros. Encurta o `Finish` por frame do FE (760 → 255 µs). `4096` volta ao período antigo. |
| `EDEN_POLICY=nome=modo,...` | L4 onda 1: `held_write_grain=grain-4/legacy-64`, `held_write_merge=on/off`. Nomes e modos exatos; veja as regras abaixo. |
| `EDEN_DIRTY_GRAIN=4/64` | Apelido do grão da L4 (padrão `grain-4`, mitigação; `64` seleciona `legacy-64`, com defeito conhecido). Outro valor, inclusive vazio, é erro. |
| `EDEN_HELD_WRITE_MERGE=0/1` | Desliga a junção das escritas seguradas do jogo antes de aplicá-las aos caches (ligada por padrão: regiões contíguas ou sobrepostas na mesma página de 4 KB viram uma; na praça, ~400 regiões por lote viram ~38). Apelido estrito: só `0`/`1`; qualquer outro valor presente é erro. |
| `EDEN_GPU_SPLIT=0/1/2` | GPU emulada em uma thread (0), métodos na thread de trás (1) ou também macros na da frente (2, padrão). |
| `EDEN_MME_JIT=0` | Macros nativas no interpretador em vez do código compilado. |
| `EDEN_NATIVE_FRONTEND=lower/ampere/auto/compare` | Frontend de shaders nativos (padrão `lower`). |
| `EDEN_WINDOW_TITLE` | Título da janela no eden-cli / vibeden-cli (usado internamente pelo próprio frontend). |

Os testes em `src/tests/video_core/native_shader.cpp` ainda leem `EDEN_NATIVE_SHADER_FIXTURES` e afins (opcionais,
só para rodar os testes com fixtures).

## L4, onda 1

A precedência é padrão < apelido válido < `EDEN_POLICY` válido. Cada entrada é uma transação:
qualquer erro em `EDEN_POLICY` descarta todos os seus itens, preservando os padrões e aliases válidos.
Um alias inválido não desfaz o outro. Erros aparecem em ERROR, com o valor recebido e o aceito;
sobreposição de alias válido divergente aparece em WARNING, concordância em INFO. Erro de alias
continua visível quando `EDEN_POLICY` seleciona um valor válido para o mesmo campo.

Exemplos: `EDEN_POLICY=held_write_grain=legacy-64` equivale ao alias `EDEN_DIRTY_GRAIN=64`;
`EDEN_POLICY=held_write_merge=off` equivale a `EDEN_HELD_WRITE_MERGE=0`.
`EDEN_POLICY=held_write_grain=grain-4,held_write_merge=off` seleciona ambos.
Não há preset selecionável; split, High, Settings e as demais chaves continuam fora do registro.

**D1:** o alias de merge agora aceita exatamente `0` e `1`. Textos que começam com `0` mas não
são exatamente `0` (`00`, `0abc`, `0 `, `0x0` etc.) antes desligavam a junção; agora são erro e,
sem override válido, deixam o padrão on. Outros textos inválidos, inclusive vazio, já resultavam
em on e agora também geram erro. Os padrões e entradas válidas não mudaram.

**D2:** o primeiro acesso a qualquer política congela as duas juntas por processo. Alterações
programáticas do ambiente entre os dois primeiros usos antigos não são reconfiguração suportada.
O perfil deve estar definido antes de iniciar o processo, como o `vibeden.ps1` já faz.

Cada partida reanuncia o mesmo snapshot em `[Policy]`; a linha antiga do grão e o relatório
periódico continuam. `observed` mostra valores brutos atuais de chaves conhecidas fora do registro
(`raw values, effect not interpreted; not owned by registry`), sem interpretar efeitos nem provar
valores cacheados. Settings são uma seleção no início, não um resumo permanente de toda a GPU.
O experimento `EDEN_CPU_WRITE_PAGES` continua rejeitado e implementado fora da L4; sua remoção é outro item.

Os aliases saem quando todos os perfis locais usarem `EDEN_POLICY` e os scripts do planejador deixarem
de depender da linha antiga. Até lá, o anúncio recomenda a forma `EDEN_POLICY` equivalente.
Perfis de validação e A/B: `l4-policy-design.md` 5.10 e resultado em 5.15. Copiar o novo
`tools/windows/vibeden.ps1` para `E:\GitRepos\vibeden-tools` para guardar todas as linhas `[Policy]`
com timestamps, na ordem, no `.info`; o log continua sendo a referência.
