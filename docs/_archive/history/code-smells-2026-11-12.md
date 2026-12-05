# Maus cheiros no código: olhada geral do revisor (2026-11-12)

Pedido do usuário (2026-11-12): olhada geral no código à procura de maus cheiros, com análise mais funda e sem testes
pesados. Árvore lida: `d1c6e1a`. É leitura e contagem; nada rodou além de buscas e scripts descartáveis. **Nenhum item
daqui é [B]:** são deixas (`Smell-D<n>`) para o planejador ordenar pela regra de `AGENTS.md` 1 (o que faz jogo rodar
vem antes de limpeza). Onde um cheiro já é [B] ou item de outro parecer, a linha aponta para ele.

**Estado:** completo. Seções 1 a 3: caminhos quentes herdados (tradutor nativo, caches, rasterizador, pipeline), lidos
pelo revisor. Seção 4: arquivos de diagnóstico, políticas, áudio, vídeo e o parser de contêiner, varridos por subagente
(Sonnet, esforço médio; 35 arquivos lidos inteiros) e conferidos pelo revisor onde está dito. Seção 5: por onde atacar
os de estrutura.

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

## 4. Diagnóstico, políticas, áudio, vídeo e contêiner

**Conferidos pelo revisor no código (verificado por leitura em `d1c6e1a`):**

| # | Cheiro | Evidência | O que caberia |
| --- | --- | --- | --- |
| Smell-D15 | **Árvore de diretórios do contêiner NUP aceita um filho com vários pais e depois expande cada aresta.** Uma cadeia de ~40 níveis com dois filhos iguais por nível monta 2^40 nós | `nup_container.cpp`: `ValidateDirTree` recusa ciclo e profundidade, mas no caso `Done` só atualiza a altura; `BuildDirTree` é recursiva por aresta. Porte do Eglantine (`3991c93`). Só com arquivo forjado (o TOC tem hash) | recusar diretório referenciado duas vezes, ou montar cada nó uma vez |
| Smell-D16 | **Tamanho descomprimido do arquivo do contêiner sem teto.** `std::vector<u8> out(uncompressed_size)` com o valor do TOC; `VerifyIntegrity` lê o membro inteiro para a memória para conferir o hash | `nup_container.cpp`, `NupVfsFile::Decompress` e `VerifyIntegrity`; `Parse` limita o extent contra o tamanho do arquivo, não o `size` | teto pelo tamanho do extent e pela razão máxima do zstd; hash em blocos |
| Smell-D17 | **Pacote H.264 recusado fica na fila.** `SendPacket` falha, a função lança sem tirar o pacote; o próximo `PumpOutput` manda o mesmo. Se a recusa for permanente, a fila de 8 enche e o stream para (hipótese: depende do motivo da recusa) | `native_video_decoder.cpp`, `DecodePendingH264`: o `pop_front` só existe no caminho de sucesso | tirar o pacote recusado e contar; ou distinguir "tente de novo" de "inválido" |
| Smell-D18 | **Três threads criadas e encerradas por quadro de vídeo** na conversão para RGBA | `native_video_decoder.cpp`: `std::array<std::jthread, ConversionThreads - 1>` dentro do laço de quadros; custo não medido no arquivo | um grupo de threads do decodificador, reaproveitado |
| Smell-D19 | **A janela do relatório da thread de trás não recomeça na partida seguinte.** `window_time` e `window_stamp` são estáticos do arquivo; o primeiro relatório da segunda partida divide os contadores pelo tempo desde a partida anterior | `back_thread_stats.cpp`, `Report`; mesma família de Smell-D4 | zerar a janela e os contadores onde a sessão começa |
| Smell-D20 | **Tetos silenciosos na descoberta de exclusões da tabela de texturas.** Mais de 32 candidatos, a quarta exclusão, profundidade 32, 256 visitados: a lista volta parcial, sem contador. Um handle com exclusão não descoberta amostraria registro que devia ser excluído (hipótese sobre o efeito) | `buffer_texture.h`, `Tracker::Exclusions` | contar por motivo em `FormCounts`, que já existe para "nada aqui é silencioso" |
| Smell-D21 | **`read_cbuf` chamado depois de o operando falhar** | `index_program.h`, `EvaluateIndexProgram`, caso `Cbuf`: `operand()` marca falha e a leitura ainda acontece com zero | sair antes da leitura |

**Do relato do subagente, não conferidos por mim (grau: relato; cada um diz o que o confirma):**

- textos de diagnóstico em buffer fixo que cortam em silêncio: `list_diag/protocol.h`, `SummaryLines` (`char b[320]` e
  `b[900]` com dezenas de `%llu`); `frame_stats.h`, `Format` (512 bytes, usado em mensagem de erro com o caminho do CSV);
- `list_diag/protocol.h`: `Retire` copia `p.len` bytes para um vetor de 64 sem conferir o limite (só o escritor o
  garante); `NotePop` faz `(end - 1) >> 12` e laço por página, que dá a volta se `end <= start`; `PushForced` avança a
  cabeça ao descartar um evento e o `Drain` para no buraco;
- `nx2_audio_services.h`: o comentário diz que todo acesso ao stream é sob o mutex, e `AcquireStateChangeEvent` e
  `AcquireDataEvent` leem sem ele; `AcquireSinkStream` sem teste de nulo; o buffer do jogo só é conferido como mapeado
  em `CreateStream`, e o temporizador de 5 ms segue lendo;
- `native_video_decoder.cpp`: escrita NV12 com largura ímpar igual à do pool; `192` como cópia privada do número de
  syncpoints, com `return` silencioso acima dele; `h264_timestamps` só perde entrada quando o quadro sai; limitadores
  `static` de função (o mesmo de Smell-D4);
- `nup.cpp`, `BuildNacp`: a cópia do publisher para o developer feita duas vezes; rejeições de `Parse` sem linha dizendo
  qual conferência falhou;
- `policy_registry.h`: `Resolve` lê `selected[0..6]` por posição, sem `static_assert` que amarre à tabela;
- `back_thread_stats.cpp`: índices de `images_deleted_by[...]` escritos à mão na ordem dos argumentos do formato;
- `storage_buffer_size.h`: contadores e orçamentos de log globais do processo (Smell-D4); `EffectiveStorageRangeLimit`
  com página zero dá a volta;
- `upload_reorder_flow.h`, `RunInlineMemory`: `static_cast<u32>(copy_size)` ao lado de um `memcpy` com o valor inteiro;
- `frame_stats.h`, `Session::NoteRefusal`: busca linear num vetor sem teto, sob o mutex que o caminho de apresentação
  também pega.

**Lidos e sem achado (relato):** a aritmética de máscara e de shift de `gpu_dirty_memory_manager.h` e de
`usage_tracker.h`, os orçamentos de `sample_segments.h`, o parser de `common/policy.h`, as gerações de `ledger.h`.

**Padrões que se repetem:** texto de diagnóstico em buffer fixo; estado estático que não recomeça com a partida; teto
ou retorno antecipado sem contador; tamanho vindo de arquivo, do jogo ou de outra camada usado sem conferência local;
número mágico ou posição sem ligação com a fonte.

## 5. Por onde atacar os de estrutura

Regra comum: passos mecânicos, um efeito por commit, com prova de saída idêntica antes e depois, feitos quando o
próximo item já for mexer na área (`AGENTS.md` 4, "aproveitar a obra").

- **Smell-D9 (lowering).** Rede: `tools/native-lowering-diff` sobre o zip ("programa aceito não muda"). (1) funções
  `constexpr` para as codificações mais repetidas; (2) nomes para os registradores de rascunho e um verificador, só de
  teste, de rascunho pego duas vezes na sequência de uma instrução; (3) um `case` por função, por família, com tabela
  de opcode, uma família por vez quando o S15 tocar nela; (4) motivo de recusa por enumeração mais o ponto de origem;
  (5) a linha 166 vira coluna da tabela de opcodes.
- **Smell-D10 (`ConfigureImpl`).** Os 12 `static thread_local` numa estrutura só, do rasterizador; o caminho de tabela
  em buffer numa classe própria com teste; os fatos do pipeline calculados no construtor, com caminho curto para
  pipeline sem recurso nativo; recusa por draw com código de retorno em vez de exceção (resolve Smell-D3 junto).
- **Smell-D11 (`Report`).** O molde de `mesh_stats.h`: contadores, `Report(contadores, segundos)` e teste do formato,
  um grupo de linhas por vez.
- **Smell-D12 (arquivo de teste).** Partir pelas tags, com cabeçalho comum para os ajudantes; o caso dos dumps em
  arquivo próprio, com o carregador que confere a fase (S15-B7); o `ir_suite.sh` compila só o arquivo do caso.
- **Smell-D13 e D14.** Um ajudante único de leitura de chave (valida, falha com erro, escreve a configuração efetiva);
  as duas instruções de mesh acrescentadas ao Sirit.
- **Ordem sugerida:** a estrutura de rascunho do `ConfigureImpl` e as linhas do `Report` (baratas e sem risco); os
  passos 1 e 2 do lowering antes da próxima família do S15; o arquivo de teste quando o codador for acrescentar casos.

## 6. Decisões do planejador (2026-11-12)

Ordem pela regra de `AGENTS.md` 1: falha silenciosa e defeito possível no caminho dos jogos de referência primeiro;
estrutura quando a próxima obra já passar pela área ("aproveitar a obra", `AGENTS.md` 4).

- **Entram na obra que já está aberta (pedidos do codador, `inbox/coder.md`):**
  - **Smell-D6 e Smell-D7, no delta do B4** (o codador já mexe em `vk_rasterizer.cpp`): `drawing_indirect` e
    `drawing_instances` passam por argumento; e o draw de mesh tira os grupos da contagem crua do registrador, sem a
    conversão de quads de `MakeDrawParams`, ou o relato diz por que a conversão é certa (hipótese de defeito: com a
    topologia do registrador em `Quads`, o número de grupos sairia multiplicado por 1,5).
  - **Smell-D1, já coberto** por S15-B7 e S15-D33 (`native-shader-gaps.md` S15.52).
  - **Smell-D12, a parte do caso dos dumps:** junto do conserto de fase (S15-B7), o caso `[.native-shader-captured]`
    vai para arquivo próprio, com o carregador que confere a fase. O resto do arquivo de teste fica para quando o
    codador acrescentar casos na área.
- **Lote localizado novo, depois dos pedidos atuais do codador (falha silenciosa ou log sem limite):**
  - **Smell-D2:** binding de storage nativo que vira `NULL_BINDING` ganha contador por motivo (não mapeado, trecho zero,
    faixa zero) na linha `Native storage bindings` e aviso limitado;
  - **Smell-D3, a parte do log:** `Graphics descriptor binding failed` limitado e contado, como o aviso vizinho; trocar a
    exceção por código de retorno fica com Smell-D10;
  - **Smell-D4 e Smell-D19:** limitadores de log, avisos `static` e a janela do relatório recomeçam a cada sessão (a
    segunda partida no mesmo processo é a mesma medida que a primeira; `AGENTS.md` 7 conta com isso);
  - **Smell-D20 e Smell-D21:** os tetos da descoberta de exclusões contam quando agem; `EvaluateIndexProgram` sai
    antes de ler o cbuf quando o operando falhou;
  - **Smell-D8:** `gpu_split.cpp` chama `TuringMacroJitEnabled` em vez de interpretar `EDEN_MME_JIT` de novo.
- **Estrutura, na ordem que a seção 5 sugere, só quando a área for tocada:** Smell-D10 (as 12 `static thread_local` numa
  estrutura do rasterizador e os fatos do pipeline no construtor) entra também como candidato de desempenho
  (`perf-ledger.md` M.2, CQ6), porque roda por draw; Smell-D11 a cada linha nova do relatório; Smell-D9 passos 1 e 2
  antes da próxima família do S15; Smell-D13 e Smell-D14 no backlog.
- **Backlog, fora do caminho dos jogos de referência hoje (`docs/backlog.md`):** Smell-D15 e Smell-D16 (contêiner NUP com
  entrada maliciosa: o arquivo vem do próprio usuário; risco dito), Smell-D17 e Smell-D18 (vídeo: pacote H.264 recusado
  que trava a fila; três threads por quadro), e os itens do subagente da seção 4, que ainda precisam ser conferidos
  (grau: relato).
