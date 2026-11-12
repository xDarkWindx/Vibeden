# Maus cheiros no código: olhada geral do revisor (2026-11-12)

Pedido do usuário (2026-11-12): olhada geral no código à procura de maus cheiros, com análise mais funda e sem testes
pesados. Árvore lida: `d1c6e1a`. É leitura e contagem; nada rodou além de buscas e scripts descartáveis. **Nenhum item
daqui é [B]:** são deixas (`Smell-D<n>`) para o planejador ordenar pela regra de `AGENTS.md` 1 (o que faz jogo rodar
vem antes de limpeza). Onde um cheiro já é [B] ou item de outro parecer, a linha aponta para ele.

**Estado:** primeira parte (caminhos quentes herdados: tradutor nativo, caches, rasterizador, pipeline). A varredura
dos arquivos de diagnóstico, políticas, áudio e do parser de contêiner entra na seção 4, num commit seguinte.

## 1. Os que podem virar defeito ou custo (em ordem)

| # | Cheiro | Evidência (verificado por leitura, salvo dito) | O que caberia |
| --- | --- | --- | --- |
| Smell-D1 | **O dump de shader não diz onde o programa começa.** O `.ash` de um título nativo é gravado a partir de `initial_offset` (`0x50`) e o nome não leva isso; quem carrega tem de adivinhar a fase das palavras de escalonamento | `shader_environment.cpp`, `DumpImpl` e `ComputeEnvironment`; foi a causa de S15-B7 (um teste inteiro traduziu programas com uma instrução em cada quatro pulada, e três itens abertos em cima disso) | o dump grava ao lado o endereço inicial e o que a tradução leu (S15-D33); o carregador confere a fase |
| Smell-D2 | **Falha de binding de storage nativo sem rastro.** Ponteiro não mapeado, trecho contíguo zero ou faixa de tamanho zero devolvem `NULL_BINDING` com `LOG_DEBUG` ou nada, e o shader passa a ler zeros | `buffer_cache.h`, `NativeStorageBinding` e `StorageBufferBinding`; os contadores `native_ssbo_*` só contam os que deram certo; mesma família de S15-I2 (atômico global sem buffer devolve 0) | um contador de bindings nulos na linha `Native storage bindings` e aviso limitado, como o de faixa cortada |
| Smell-D3 | **Erro por draw sem limite de log.** `PrepareDraw` escreve `Graphics descriptor binding failed` a cada draw que lança, sem contador; o aviso vizinho (`Native graphics draw failed`) é limitado. A recusa por draw é feita com exceção, que custa caro quando se repete | `vk_rasterizer.cpp`, `PrepareDraw`; os 10 `throw Shader::...` de `ConfigureImpl` | limitar como os outros (primeiros N e potências de dois, com o total); S15-D27 é o mesmo cheiro no cabeçalho de mesh |
| Smell-D4 | **Limitadores de log e avisos em `static` de função sobrevivem à partida.** A segunda partida no mesmo processo não ganha os "primeiros 8" avisos, porque a primeira já os gastou | 28 `static std::atomic` de função nas pastas de vídeo, shader e nvdrv (8 só em `vk_rasterizer.cpp`); `TableElementWarnings` e `SingleRecordWarnings` como `static` dentro de `ConfigureImpl` | os limitadores vivem no objeto da sessão (rasterizador, cache), ou são zerados onde o diagnóstico já começa sessão nova (`AGENTS.md` 7) |
| Smell-D5 | **A geração do mapeamento sobe antes de a tabela mudar** | já é 7.9-B7; o `contiguous_runs` de hoje tem a mesma janela | 7.9.36 |
| Smell-D6 | **Parâmetros escondidos em membros.** `drawing_indirect` e `drawing_instances` são postos por `Draw`/`DrawIndirect` e lidos dentro de `PrepareDraw`; um caminho novo que chame `PrepareDraw` sem pôr os dois herda o valor do draw anterior | `vk_rasterizer.h` e `.cpp` (B4 passo 7 e 8) | passar por argumento, como `is_indexed` |
| Smell-D7 | **Contagem de grupos de mesh passa pela conversão de quads.** `MakeDrawParams` multiplica `num_vertices` por 6/4 quando a topologia do registrador é `Quads`, e o draw de mesh usa esse número como grupos | `vk_rasterizer.cpp`, `MakeDrawParams` e `PrepareDraw`; igual à referência; hipótese (não sei que topologia o jogo deixa no registrador) | ler a contagem crua para o mesh; contador de "topologia de quads num draw de mesh" |
| Smell-D8 | **Chave de experimento lida em dois lugares.** `EDEN_MME_JIT` é interpretada em `macro_turing_jit.h` (`TuringMacroJitEnabled`) e de novo, à mão, em `gpu_split.cpp` | os dois arquivos | o segundo chama a função do primeiro |

## 2. Estrutura: onde mexer custa caro

| # | Cheiro | Números (medidos por script nesta leitura) | Risco |
| --- | --- | --- | --- |
| Smell-D9 | **`LowerToMaxwellPass` é uma função só.** | `lower_to_maxwell.h`: 4.270 das 4.358 linhas; 154 `case` de opcode; 258 `return fail(...)`; 483 usos de 120 codificações Maxwell escritas como literal de 64 bits (`0x5c98000000000000ULL` 45 vezes, `0x5c10000000000000ULL` 47); 328 usos dos registradores de rascunho 250 a 253 como número; uma linha de 940 caracteres (a 166, um `||` de ~60 opcodes) | cada família nova (S10 a S15) edita a mesma função; um registrador de rascunho reutilizado no meio de uma sequência não é pego pelo compilador; as mensagens de recusa repetidas (`native texture descriptor buffer conflict` 11 vezes) não dizem qual ramo recusou |
| Smell-D10 | **`GraphicsPipeline::ConfigureImpl` cresceu para 825 linhas.** | 19 lambdas aninhadas; 12 `static thread_local` declarados dentro da função (11 vetores e um memo; um teste de guarda por declaração, por draw); dois `static` de aviso; fatos que só dependem do pipeline recalculados por draw (o `any_of` de `VprsTableIndex` no topo) | é o caminho de todo draw; o estado de rascunho fica invisível para quem lê o cabeçalho da classe |
| Smell-D11 | **`BackStats::Report` tem 720 linhas** e é o único consumidor de dezenas de contadores espalhados | `back_thread_stats.cpp`; as linhas novas (`[Mesh]`, P8, D1 a D5) já nasceram em cabeçalho próprio com teste, que é o molde certo | o que ainda está dentro de `Report` não tem teste de formato |
| Smell-D12 | **Um arquivo de teste de 16.351 linhas com 450 casos** | `src/tests/video_core/native_shader.cpp`; 13 `getenv`; o caso `[.native-shader-captured]` tem 209 linhas e faz três coisas conforme variáveis de ambiente | recompilar o arquivo inteiro para um caso; foi nesse caso que S15-B7 se escondeu |
| Smell-D13 | **Configuração por `getenv` solto fora da L4** | 14 chaves `EDEN_*` lidas por `getenv` em `video_core` e `shader_recompiler`, cada uma com o seu parser (`EDEN_NX2_RESETFIX`, `EDEN_INLINE_DEFER`, `EDEN_FLUSH_DRAWS`, `EDEN_GPU_SPLIT`, `EDEN_GPU_HIGH_PARTS`, `EDEN_NATIVE_FRONTEND`...); a maioria é herdada dos forks | valor inválido tratado de um jeito em cada lugar; `AGENTS.md` 4 já manda as novas para a L4 |
| Smell-D14 | **Marcadores `OpStore` inválidos trocados no binário** para as duas instruções de mesh que o Sirit não tem | `emit_spirv.cpp`, `PatchMeshInstructions` (herdado da referência; lança se não achar o marcador uma vez) | funciona, mas qualquer passe futuro sobre o módulo antes do patch vê SPIR-V inválido; a saída limpa é acrescentar as duas instruções ao Sirit |

## 3. O que olhei e não é cheiro

- Os `catch (...)` das pastas de vídeo (4): todos registram e relançam ou marcam a sessão como falha.
- O memo de samplers `static thread_local` de `ConfigureImpl`: é zerado a cada chamada (`LookupMemo::Reset`).
- Pipelines de compute que falham: o nulo fica no mapa, não há nova tradução por quadro.
- `register_write_repeats` (global sem atômico): a ordem entre a frente e a trás está explicada no comentário e passa
  pelo dreno.
- As três leituras de ambiente novas desde 2026-11-10 são feitas uma vez, em construtor.
