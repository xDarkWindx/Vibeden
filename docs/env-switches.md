# Variáveis de ambiente

Lista conferida contra os `getenv` de `src/` em 2026-11-07 (`grep -rhoE '"EDEN_[A-Z0-9_]+"' src`). Desde 2026-11-03 o
fork não segue mais upstream, e o código de diagnóstico da fase de bring-up foi removido (capturas `EDEN_NATIVE_*`,
traces, profilers, experimentos A/B); as notas antigas que ainda citam essas variáveis estão em `docs/history/`.
Toda variável nova entra aqui no mesmo commit que a lê. As que não são da L4 aparecem cruas na linha `[Policy] observed`
(`core/policy_registry.h`, `kObservedNames`), sem interpretação.

### Políticas (L4, onda 1)

| Variável | Efeito |
| --- | --- |
| `EDEN_POLICY=nome=modo,...` | `held_write_grain=grain-4/legacy-64`, `held_write_merge=on/off`. Nomes e modos exatos; regras na seção "L4, onda 1". |
| `EDEN_DIRTY_GRAIN=4/64` | Apelido do grão (padrão `grain-4`, mitigação; `64` seleciona `legacy-64`, com defeito conhecido). Outro valor, inclusive vazio, é erro. |
| `EDEN_HELD_WRITE_MERGE=0/1` | Apelido da junção das escritas seguradas do jogo antes de aplicá-las aos caches (ligada por padrão: regiões contíguas ou sobrepostas na mesma página de 4 KB viram uma; na praça, ~400 regiões por lote viram ~38). Só `0`/`1`; outro valor presente é erro. |

### Comportamento fora da L4 (ainda `getenv` direto)

| Variável | Efeito |
| --- | --- |
| `EDEN_GPU_SPLIT=0/1/2` | GPU emulada em uma thread (0), métodos na thread de trás (1) ou também macros na da frente (2, padrão). |
| `EDEN_FLUSH_DRAWS=N` | Período de envio do trabalho à GPU real, em draws (32 a 1048576, múltiplo de 32). **Padrão: 128 nos títulos do Switch 2** (desktop; de 226162edf do PokeDinner), ~4128 nos outros. Encurta o `Finish` por frame do FE (760 → 255 µs). `4096` volta ao período antigo. |
| `EDEN_GPU_HIGH_PARTS=máscara` | Liga partes do nível High com a precisão em Fast (decimal ou `0x`): 1 releitura de parâmetros de macro, 2 flush de texturas escritas pela GPU, 4 flush antes de invalidar, 8 ordem dos payloads de semáforo (`video_core/accuracy_parts.h`). |
| `EDEN_NX2_MACRO_REFRESH=1` | Releitura de parâmetros de macro nos canais do Switch 2 em qualquer nível; conserta o terreno do Bananza, desligada por padrão (custo no FE não medido; tira as macros da frente). |
| `EDEN_NX2_RESETFIX=0` | Desliga o reset dos registros indiretos feito na CPU no lugar do programa reconhecido pela chave (terreno do Bananza; `vk_rasterizer.cpp`, `TryNx2IndirectReset`). Ligado por padrão. É o candidato a handler da L5 (`architecture-plan.md` 5.1, passo 4). |
| `EDEN_NX2_AV1_DECODER=gav1\|ffmpeg` | Experimento O1g: escolhe o backend AV1 na abertura; padrão gav1, ffmpeg usa dav1d/Cpu ou hardware/Gpu. Loga configuração efetiva e fallback de abertura; erro posterior segue decode_error. Remover depois do A/B decidir o backend. |
| `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` | Depois do fim de um vídeo, a liberação de imagem do decodificador completa na hora (`native_video_decoder.cpp`). Desligado por padrão. |
| `EDEN_MME_JIT=0` | Macros nativas no interpretador em vez do código compilado. |
| `EDEN_NATIVE_FRONTEND=lower/ampere/auto/compare` | Frontend de shaders nativos (padrão `lower`). |
| `EDEN_NO_HEAP_REUSE=1` | Desliga o reaproveitamento de bancos de texturas e dos descritores (para isolar textura errada). |
| `EDEN_WINDOW_TITLE` | Título da janela no vibeden-cli (usado internamente pelo próprio frontend). |

### Experimentos (desligados; cada um com destino)

| Variável | Efeito |
| --- | --- |
| `EDEN_INLINE_DEFER=1/2` | Desligado; não ganhou no saldo (`back-thread-split-plan.md` 3.20). Um upload inline sem dados da GPU na região adia para o próximo `FlushCaching` a invalidação dos caches de buffer e shader (`1`, seguro) ou também a de texturas (`2`, como no PokeDinner, com risco documentado). Destino a decidir. |

### Diagnóstico (desligado por padrão)

| Variável | Efeito |
| --- | --- |
| `EDEN_BACK_THREAD_STATS=1/2` | Loga a cada 4 s onde a thread de trás gasta o tempo (trechos do `PrepareDraw`, descritores, esperas no scheduler, worker do Vulkan, locks dos caches, frente do split) e grava o CSV de quadros (FrameStats). `2` serializa os carimbos (`lfence`). Custa ~1-2%: usar nos dois braços de um A/B (`AGENTS.md` 7). |
| `EDEN_QUERY_SEGMENT_VALUES=0/1` | Diagnóstico 7.5: desligado por padrão; confere o absoluto CPU contra o snapshot da redução GPU em cada checkpoint. Retém até oito downloads, acrescenta cópia e invalidação, loga valores/época/precisão; não usar para medir custo. Nos drivers CPU-only registra só CPU, sem alegar validação GPU. Remover depois do A/B do 7.5. |
| `EDEN_TEXTURE_TABLE_STATS=1` | Loga a cada 4 s as estatísticas das tabelas de texturas e dos bancos. |
| `EDEN_LIST_DIAG=pop,blk[,blkcmp]` | Coerência das escritas seguradas (`list-diag-design.md`, seção 12). Ajustes: `EDEN_LIST_DIAG_SAMPLE` (1 em N páginas, padrão 8), `EDEN_LIST_DIAG_SEED`, e para o `blkcmp` `EDEN_LIST_DIAG_BLKCMP_SEED`, `_ODDS` (padrão 4), `_BUDGET` (5/s), `_BURST`, `_MAXBYTES` (4096). O `blkcmp` faz `Finish` e zera as queries de oclusão. |
| `EDEN_LIST_DIAG=cmd` | A3/A4 opt-in explícito (combinável com `pop,blk`; fora de `=1` e `list`). Referência histórica privada de command list no dono Vulkan/nativo; fonte executada intacta. 64 KiB, 1 amostra/s, burst 2, uma em voo incluindo quarentena, 250 ms cooperativos; ledger 1024/canais 128. Faz submit/cópia/espera e perturba oclusão (7.5). Nunca comprova ausência de A/M/G nem causalidade visual; rotas NI fora da cópia direta do ring indisponíveis. Ferramenta permanece enquanto a 4.2 estiver aberta; uso corretivo exige desenho próprio. Detalhe: `gpu-produced-data-plan.md` 13.13/13.15/13.16. |

### Removidas

| Variável | Quando e por quê |
| --- | --- |
| `EDEN_CPU_WRITE_PAGES=N` | 2026-11-09, mecânica: experimento rejeitado (o jogo "parece 10 FPS", `back-thread-split-plan.md` 3.13); o padrão (N = 1) é o código que ficou. A estatística "held on one of the core's last 16 held pages" continua sob `EDEN_BACK_THREAD_STATS`. |
| `EDEN_NATIVE_SKIP_HASH=<hex>,...` | 2026-11-09, mecânica: diagnóstico O1h com destino "apagar quando o S7 fechar"; o S7 fechou quanto à causa (teto de 8 MiB, `ocarina-plan.md` O0.13.10). Não era observada pela L4. |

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
O `EDEN_CPU_WRITE_PAGES` (experimento rejeitado) saiu do código em 2026-11-09; continua em `kObservedNames` para que a
linha `observed` diga `(removed rejected experiment; no effect)` a quem ainda o defina, em vez de ignorá-lo em silêncio.

Os aliases saem quando todos os perfis locais usarem `EDEN_POLICY` e os scripts do planejador deixarem
de depender da linha antiga. Até lá, o anúncio recomenda a forma `EDEN_POLICY` equivalente.
Perfis de validação e A/B: `l4-policy-design.md` 5.10 e resultado em 5.15. Copiar o novo
`tools/windows/vibeden.ps1` para `E:\GitRepos\vibeden-tools` para guardar todas as linhas `[Policy]`
com timestamps, na ordem, no `.info`; o log continua sendo a referência.


## Parecer do lote mecânico sobre `8afad4f` (revisor, 2026-11-09)

**b7453ec, eb1ebc0 e 964c661 aprovados por leitura, sem [B].** Os casts do gather
estreitam valores de máscara/contagem limitados a quatro, sem mudar a seleção.
Em memory.cpp, substituir pages=1 no pai elimina exatamente o ramo pages>1 removido:
last_address, chamada OnCPUWrite, retorno sem coleta e marcação mantêm a ordem.
Com BackStats ligado, ForgetBefore/Remembers/Remember conservam o anel de 16 e o
contador would_hit; desligado, o anel não roda. A chave continua observada como sem
efeito; só o contador exclusivo do experimento saiu. Remoção de skip-hash acompanha
call site, parser, include, CMake e caso exclusivamente seu; o caminho sem a chave
continua. Parecer de O1h.2 é da remoção, não aprovação retroativa do diagnóstico antigo.

Relatos de policy-harness e aproximação MSVC conferidos no validation-log, não
repetidos. **[D]** memory.cpp não compilado nesta revisão nem pelo relato na nuvem;
Windows e a linha de estatísticas permanecem como validação. Só leitura/diff check,
sem harness/mutantes/sanitizers/jogo/A-B novos.
