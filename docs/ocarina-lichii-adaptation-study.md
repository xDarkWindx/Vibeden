# Ocarina: mecanismos do Lichii e capacidade de adaptação do Vibeden

Revisor, 2026-11-07. Comparação com o Vibeden `eb6327a` e o repositório solicitado
[`zortos293/Lichii`](https://github.com/zortos293/Lichii), branch padrão `nx2`, observado em
[`91d1aada6b0d253885d9eafec889349c492d9744`](https://github.com/zortos293/Lichii/tree/91d1aada6b0d253885d9eafec889349c492d9744).
SHAs abaixo são do Lichii, salvo indicado. Referências locais são relativas a `src/`.

**Método e limite:** pesquisa do histórico por Ocarina/OoT, arbitragem e desempenho; leitura dos diffs pequenos e
dos hunks relevantes dos grandes, seguida de comparação dos consumidores locais. Não é revisão completa do fork,
dos commits agregadores ou de todos os testes deles. Resultados de jogo e porcentagens nos commits são relatos
dos respectivos autores, não medições nossas. Nenhum port, download de executável, jogo, build ou teste de driver
foi executado. Este documento é inspiração para desenhos próprios, não autorização para cherry-pick.

### Como usar este levantamento (esclarecimento do usuário, 2026-11-07)

As fontes ajudam a descobrir **o que o jogo precisa e por que precisa**. Nomes de funções, tamanhos de arrays,
APIs Vulkan e técnicas de cache citados abaixo descrevem soluções externas e o estado local; não são uma
especificação para reproduzir a mesma forma. Cada item futuro segue `architecture-plan.md` 2.3: consumidor →
requisito observável → evidência → solução local → teste. A implementação pode ser inteiramente diferente.

| Comportamento a investigar/preservar | Por que importa | Estratégia livre no Vibeden |
| --- | --- | --- |
| Espera com comparação de 64 bits | Threads dependem do valor inteiro, sem truncamento | Integrar ao árbitro local mantendo a ABI e as garantias da espera |
| Executar as macros efetivamente enviadas | Upload/entrada descartados deixam trabalho necessário sem execução | Rever capacidade e representação de código, interpretador e JIT; o array externo não é a especificação |
| Efeitos de task/mesh e operações de warp | Geometria, atributos e trabalho dependente precisam corresponder ao programa | Backend nativo ou tradução equivalente comprovada; não exigir uma extensão host só porque outro fork a usa |
| Resultado visível na posição do consumidor | Culling e comandos podem depender de writes/queries anteriores | Dependências/publicação no protocolo local, com conclusão suficiente para aquele consumidor |
| Acesso aos objetos realmente apontados | Pool e ponteiro carregado podem alcançar dados além do binding escolhido | Bindings, segmentação ou outro roteamento correto, respeitando memória, aliasing e limites |
| Ordem de clear, cópia e leitura | Uma operação adiada pode apagar o resultado posterior | Resolver no dono local da ordem, seja scheduler, cache ou representação das operações |

Esses requisitos têm o grau das evidências de cada seção, não todos o grau de observação local do jogo. Distinguir
capture/execução, contrato da ISA/ABI/API e hipótese inferida do diff. Se uma restrição ou a simplicidade levar à
mesma técnica externa, usá-la com justificativa e validação; não há obrigação de inventar uma forma diferente.

## 1. Resultado da comparação

**A arquitetura admite a maior parte dos mecanismos como extensões dos contratos existentes. A implementação
atual não está pronta para receber todos como patches pequenos.** Boot, execução de macros, shaders, queries e
task/mesh são frentes distintas. Corrigir `WaitIfEqual64` sozinho não entrega renderização correta do Ocarina.

As maiores lacunas novas em relação à auditoria `implementation-plan-audit.md` são:

1. capacidade da RAM MME, incluindo a representação pré-decodificada própria do Vibeden;
2. ausência de suporte à semântica task/mesh; a solução nativa Vulkan exige extensão coordenada de engine,
   compilador e recursos, e uma tradução alternativa precisa provar equivalência;
3. ordem de clears adiados antes de cópias e publicação de queries antes de leituras MME;
4. cobertura parcial de gathers, ponteiros e atômicos — parte do mecanismo já existe, parte ainda rejeita ou
   usa uma representação insuficiente. Só comparar nomes de commits não encontra essa diferença.

O restante deve usar os critérios locais da auditoria anterior. L4 organiza escolhas existentes; não cria
suporte a instruções, estágios de shader, coerência ou conclusão que o mecanismo ainda não oferece.

## 2. Boot e execução de comandos

### K1 — arbitragem de 64 bits e validação de faixas

Fontes: [`b6706b0`, WaitIfEqual64](https://github.com/zortos293/Lichii/commit/b6706b0c29f876d0c96a56563080fce494721337)
e [`4e9c4cb`, faixas que dão a volta](https://github.com/zortos293/Lichii/commit/4e9c4cb4a1cb1beabb763433e227dc53965d9190).

O primeiro amplia o valor do wrapper AArch64 até o árbitro e distingue leitura/alinhamento do tipo 3. O segundo
corrige a validação que aceitava `base + size` com overflow, inclusive no helper novo. No Vibeden, o tipo 3 ainda
é rejeitado e o valor é estreitado para 32 bits (`core/hle/kernel/svc.cpp:1640-1645`); também
`Memory::IsValidVirtualAddressRange` soma sem verificar overflow (`core/memory.cpp:919-929`).

**Encaixe:** contrato localizado de kernel, com a cadeia e testes de A1 da auditoria. Incorporar o requisito de
faixa não circular no desenho inicial; não reproduzir a versão intermediária vulnerável. Não depende de L4 ou
do fechamento de todos os defeitos GPU. O relato externo de desbloqueio de boot não foi reproduzido aqui.

### K2 — macros acima da instrução 0x1000

Fonte: [`7969a392`, RAM Turing](https://github.com/zortos293/Lichii/commit/7969a392c2).
O Lichii aumenta a capacidade e deriva o clamp do tamanho em vez de fixar `0x1000`; o relato cita entradas
`0x1010`/`0x1018` do Ocarina que antes perdiam uploads.

**Diferença local decisiva:** `video_core/macro.h:231-235,244,261-262` tem RAM bruta de `0x3000` palavras **e**
`native_decoded_code` de `0x1000` instruções. A adaptação literal que ampliasse só a primeira permitiria escrever
fora da segunda. O interpretador usa a representação decodificada; o JIT usa a bruta e sua geração
(`macro.cpp:1363-1372`; `engines/maxwell_3d.cpp:1044-1053`). Além disso, `0x8000` palavras não é múltiplo de três;
o último grupo incompleto não pode virar um `span` de três palavras fora da RAM no decodificador local.

**Encaixe:** contrato MME localizado, com capacidade/limites comuns às duas representações, upload parcial,
invalidação do JIT e execução equivalente com JIT on/off. Testar início alto, último grupo completo, cauda
incompleta, overflow de `method * 3` e duas partidas. Não encobrir rejeições limpando flags de falha (A2).

## 3. Renderização e correção gráfica

| Família e fonte | Mecanismo lido | Estado local e adaptação |
| --- | --- | --- |
| [Boot/render, `c9ebb5c3`](https://github.com/zortos293/Lichii/commit/c9ebb5c3af672a0472ca0811392f04fab10203ab), [compute, `f356d39b`](https://github.com/zortos293/Lichii/commit/f356d39ba37019135f9bde15ae8dfb885d01293c) | Predicados/ISETP, forms uniformes, shifts, conversões e provas de CALL; compute rejeitado pode impedir geometria posterior | Cabe em L0 Ampere → Maxwell → IR → SPIR-V. Ler forma por forma; o agregador mistura kernel, shader e ferramentas, e não foi aprovado como pacote. Exigir fixtures semânticas e corpus, não apenas "compila" |
| [Shadow de ISBEWR, `b3284778`](https://github.com/zortos293/Lichii/commit/b328477840), [realinhamento, `f2960358`](https://github.com/zortos293/Lichii/commit/f2960358b8a7567ca0b2199c0a99bffdfbddc2ae) | Evitar que registradores do guest sejam confundidos com scratch/espelhos uniformes; relato de NaN/brilho na porta e rochas ausentes | Nosso teste de operandos em `lower_to_maxwell.h:280-293` tem uma lista menor e estratégia de spills diferente. Adaptar metadados dos operandos e alocação/provas, não os números de registradores da outra árvore |
| [Gathers nativos, `b8c812b`](https://github.com/zortos293/Lichii/commit/b8c812b186c34b3b4640d530d793971eaaca335c), [PTP dinâmico, `c11ea2f`](https://github.com/zortos293/Lichii/commit/c11ea2f0d43deceb7ebc6a9ab99fed319572890d) | Depth comparison, F16/rounding, offsets por tap; quando offsets não são constantes, emitir gather por tap em vez de ignorá-los | Nosso TLD4 é mais restrito (`lower_to_maxwell.h:1995-2051`) e o backend ainda avisa que ignora offsets PTP não imediatos (`emit_spirv_image.cpp:101`). Cabe em L0/backend, sem política por jogo. Medir o custo das quatro amostragens e preservar sparse/retorno/guardas |
| [Ponteiros diretos ou carregados, `b8d81e2`](https://github.com/zortos293/Lichii/commit/b8d81e2097c0c7e63cc9a2c29d92ab2bd655c793) | Uma phi/select pode escolher cbuf ou ponteiro carregado; manter candidatos e rotear o endereço real | Cabe em L3 + pass de storage, mas nossa análise de candidatos é mais simples (`ir_opt/global_memory_to_storage_buffer_pass.cpp:463-514`). Exige binding real, limites, acesso escrito e coerência da tabela; escolher uma origem incompleta por falta de slots não vira garantia exata. BDA não é pré-requisito |
| [Alcance de pools, `b7219542`](https://github.com/zortos293/Lichii/commit/b72195422b6c474c49b7143e880b882cbd3c1f46) | Endereços de instâncias e probes podem estar muito além do ponteiro-base; o relato cita folhagem a 12–18 MiB e probes a cerca de 130 MiB. Dimensionar pools de leitura pelo mapeamento e limite real do dispositivo, preservando cap das escritas | Nosso `StorageBufferSize` limita o caso nativo a 8 MiB (`buffer_cache/storage_buffer_size.h:10-19`) e não distingue table-pointer pool. Encaixa em L3/cache com classificação e bounds próprios; não aumentar todos os bindings indiscriminadamente, pois uma escrita marca a faixa ligada e pode explodir download/rastreio |
| [Atômicos globais, `59861d9`](https://github.com/zortos293/Lichii/commit/59861d9ef8fd1414c3685e3407691f4bed1b59e7) | Rotear atomics 32-bit para SSBOs; ADD F32 por CAS | O Vibeden **já** roteia 11 operações inteiras (`spirv_emit_context.cpp:1046-1087`; `emit_spirv_atomic.cpp:428-469`). ADD F32 global ainda lança exceção (`:560-561`), embora haja helper F32 para storage. Adaptar só lacunas confirmadas, incluindo semântica de memória/CAS; não substituir tudo |
| [Acessos desalinhados, `18cfe855`](https://github.com/zortos293/Lichii/commit/18cfe85563) | Dividir acessos SSBO 64/128 em palavras quando a view vetorial arredondaria o endereço; também muda dependências de compute | Views locais ainda são escolhidas só por descriptor aliasing (`emit_spirv_memory.cpp:243-261`). Cabe no backend; separar o conserto de endereço da mudança de barreiras. Testar offsets 4/8/12, limites do binding e writes; não assumir que todo pedaço desse commit só afeta AMD |
| [Demote/retorno aninhado, `77cbc3e`](https://github.com/zortos293/Lichii/commit/77cbc3e7c331c2e3c7cefb9d1ddbfa5a368b270b) | Não mover demotes através de um retorno antecipado aninhado | Nosso pass pula `branch_depth > 1` antes de contar epílogos (`structured_control_flow.cpp:882-912`), e o workaround é ligado para alguns drivers (`vk_pipeline_cache.cpp:516-518`). Encaixe localizado no compilador; teste de fluxo e SPIR-V. Baixa prioridade para a RTX do usuário, útil para portabilidade |

Nesses itens, os sintomas descritos pelos autores são pistas para escolher captures; não provam que cada patch
resolverá o mesmo sintoma aqui. A entrada de um novo jogo pede primeiro hashes de programas rejeitados e recursos
observados. Nem ausência de rejeição nem SPIR-V válido, sozinhos, provam equivalência com a ISA do guest.

### G1 — semântica task/mesh ausente; backend nativo é uma opção

Fonte: [`02504aeb`, task/mesh Vulkan](https://github.com/zortos293/Lichii/commit/02504aeb37).
Foram lidos os hunks de engine, shader cache, runtime/pipeline, descritores e draw. O código interpreta registradores
mesh do guest, identifica os programas task/mesh nos slots existentes, põe estado/header na chave de pipeline,
usa estágios Vulkan próprios e `DrawMeshTasksEXT`, sem estados de vertex input/tessellation incompatíveis.

**Verificado localmente:** `shader_recompiler/stage.h` tem apenas estágios tradicionais/compute; não há caminho
de `DrawMeshTasksEXT`, task/mesh no dispositivo/pipeline, e o lowering comenta explicitamente que formas task/mesh
não são baixadas (`frontend/ampere/lower_to_maxwell.h:1860`). Essa ausência não é resolvida pela correção de
subgrupo descrita abaixo nem por habilitar uma extensão no device.

**A arquitetura suporta o projeto**, nos contratos L0/L3 e na engine, mas exige desenho coordenado: ISA/IR/emit,
capabilities/limites do host, classificação de estágios, payload task, saídas por primitiva, descritores, dirty bits,
chave/serialização dos ambientes e draw direto/indireto. O primeiro diff externo até pula draw mesh indireto;
isso deve ser declarado como limitação, não adotado como suporte completo. No host sem a capacidade, definir
rejeição explícita/fallback comprovado. Enumerar as capacidades reais da RTX/driver do usuário, sem presumir que
a extensão nominal resolve tudo. Testes das etapas tradicionais são necessários porque há arrays/índices fixos.

Essa descrição é da estratégia **nativa Vulkan**. O requisito do guest é preservar geração de trabalho/geometria,
payloads, atributos por vértice/primitiva, sincronização e efeitos de memória do programa. Uma tradução usando
outras capacidades do host pode atender ao mesmo requisito, desde que demonstre equivalência, limites e custo;
sua viabilidade ainda não foi demonstrada neste estudo. Não transformar a ausência de `DrawMeshTasksEXT` em
prova de que somente essa API poderia atender ao jogo, nem prometer que uma alternativa já está disponível.

### G2 — warp de 32 é requisito de correção, não atalho de desempenho

Fonte: [`7223507`, tamanho de subgrupo](https://github.com/zortos293/Lichii/commit/7223507e473d364a30d7c7fa2587f7343ccf674d).
O objeto de subgroup size existia, mas não entrava no `pNext`; o conserto condiciona o uso aos warp ops e às
capacidades por estágio. O relato externo é de folhagem com buracos numa Intel/Mesa, não ganho medido na RTX.
Nosso graphics pipeline ainda constrói o objeto sem encadeá-lo (`vk_graphics_pipeline.cpp:1576-1595`).
**Encaixe:** device/pipeline e tradução de subgroup. A correção dos estágios tradicionais pode ser item localizado;
a variante task/mesh só pode ser validada após G1. Não forçar SIMD32 universalmente nem aplicar a custo de spilling
sem checar a semântica de cada operação e os limites por estágio.

### G3 — clears, queries e publicação: três problemas separados

- [`f99fb8a`, clear antes da cópia](https://github.com/zortos293/Lichii/commit/f99fb8ab7b604f60d3b25cae3a8c39f1ae258c09):
  o clear adiado deve ser realizado antes do blit/cópia/DMA que escreve depois dele. Nos caminhos locais
  `texture_cache.h:723-735,1941-1948,2797-2824` não há essa realização explícita, enquanto a criação de framebuffer
  a faz só quando ele é novo (`:589-601`). É forte candidato a teste clear → cópia → amostra em dois frames com
  framebuffer reutilizado. Encaixa no contrato de ordem do cache; preservar retornos que não escrevem e DMA só de
  leitura. Não remover clears por reconhecer um passe do Ocarina.
- [`5b89a3d`, pausa da query](https://github.com/zortos293/Lichii/commit/5b89a3daf4f7844c500dfe9d6772aae9869bff20):
  preserva a contagem entre submits. O mesmo diff volta a zerá-la quando passa de um banco; essa parte não
  satisfaz uma query legítima longa. Separar a preservação do controle de memória, como já exige o inventário 7.5.
- [`7ae3e74`, query antes de DMA MME](https://github.com/zortos293/Lichii/commit/7ae3e740147e246efb582ea173bfe54d7ec130bd):
  executar na thread dona do cache, publicar resultados e esperar a operação publicada, não apenas um callback
  de fence que pode ser imediato. Nosso front MME drena e chama `ReadMacroMemory` (`maxwell_3d.cpp:258-263,1037-1039`),
  que usa `ReadBlock` seguro e chega ao flush genérico de queries. Portanto **não é ausência de qualquer flush**:
  `QueryCacheBase::FlushRegion` pode chamar `ReleaseFences` (`query_cache_base.h:65-73`, `query_cache.h:585-586`),
  mas em Fast o callback da fence pode ser imediato, sem provar publicação do report pendente. Falta API dedicada
  `FlushQueryResults`/`GpuSplit::Run` equivalente ao diff. Uma adaptação pode começar por Defer + drain completo
  e condição que só seja publicada após os reports, preservando o dono; esperar parcialmente e tocar caches da
  frente não é equivalente. Testar queries já prontas e ainda em voo, em vez de impor espera global em toda DMA.

O deadlock de [`79f284e`](https://github.com/zortos293/Lichii/commit/79f284eab8674d5ce90165c58353fed9550efee6)
ocorria porque a thread que esperava também era quem precisava submeter o trabalho adiado. Nosso scheduler ainda
não tem o mesmo `DeferFlush`; não há uma chamada igual para simplesmente portar. O requisito **submeter/publicar
antes de bloquear seu produtor** vale para o futuro batching e complementa A3 da auditoria; não confirma que o
deadlock externo e a hipótese local sejam o mesmo defeito.

## 4. Desempenho: o que já existe, o que pode ser adaptado e o que depende de contrato

| Fonte | Comparação com o Vibeden | Recomendação |
| --- | --- | --- |
| [Bookkeeping, `079941f`](https://github.com/zortos293/Lichii/commit/079941fc6f5c8e1c8218531a8aa4b23f5a659a06) | Draw já passa o pipeline encontrado a `UpdateDynamicStates` (`vk_rasterizer.cpp:372,397,1427`); `UsageTracker::Reset` já limpa só páginas marcadas. `RangeSet::Subtract` ainda sempre chama o intervalo (`common/range_sets.inc:212-214`) | Não contar o commit inteiro como ganho novo. Avaliar misses de intervalos/query erases separadamente, com equivalência e custo de hits/misses |
| [Cache de ranges, `7c0b5e7`](https://github.com/zortos293/Lichii/commit/7c0b5e791e4a159212cd1994f64113be4dce932d), evolução em [perf9, `5f6066b`](https://github.com/zortos293/Lichii/commit/5f6066b26bb56fc0d5f2925464979bf6cdc56666) | Upstream evoluiu de cache por endereço para runs mantidos no map/unmap e snapshots. Nosso storage usa `GetMemoryLayoutSize` com lock e **já** tem cache `DeviceContiguousSize` por `mapping_generation` (`memory_manager.cpp:587-589,727-749`; `buffer_cache.h:2378-2386`) | Inspirar-se em snapshots por época, reutilizando a autoridade de mapeamento existente; não criar outra geração concorrente nem assumir que cachear apenas `MaxContinuousRange` atinge nosso hot path. Testes map/unmap/remap, kind, buracos, limites e duas address spaces |
| [Quad buffer sem Finish, `0a619ea`](https://github.com/zortos293/Lichii/commit/0a619eaaa7f5836bf00ab1fb6a530350e0cd4e56) | O local ainda faz `Finish` ao crescer (`vk_buffer_cache.cpp:179-204`) | Candidato delimitado: crescimento geométrico e aposentadoria do buffer/alocação pelo tick, não por número de frames. Medir pico de memória e latência; preservar capturas antigas. Tirar Finish também muda fronteiras de queries, portanto aplicar A4 |
| [Consulta sem lock, `2b70fc5`](https://github.com/zortos293/Lichii/commit/2b70fc5ee9b27f9d89bd597b4224bfac0561b294) | O filtro é conservador e cai no lock fora do bitmap/overflow. Nosso inventário ainda tem produtores fora de `MarkWrittenBuffer` | Contrato, não micro-otimização mecânica. Provar cobertura dos produtores, identidade física/remap e publicação; o bit não substitui a conclusão. A5 e a regra de dono continuam |
| [Inline CPU write, `3165a2b`](https://github.com/zortos293/Lichii/commit/3165a2b6f34caac9ecfbe79a4233458f186c76c9), [proteção dos downloads, `f06e901`](https://github.com/zortos293/Lichii/commit/f06e901a5462ebd9adabb18ff9df62c3494fe0cf) | Upstream troca download de página por upload dos bytes exatos e protege publicações antigas. Nós já temos inline/avisos segurados/O1, mas A/M e downloads não coerentes continuam abertos | Aproveitar a ideia de propriedade por faixa e janela antes/depois da escrita; não portar a API de avisos sem preservar W1/P0 e os ganchos diagnósticos. O1 de 4 B não substitui exatidão por byte |
| [PR #175, binding cache](https://github.com/zortos293/Lichii/pull/175), [PR #176, bancos uniform](https://github.com/zortos293/Lichii/pull/176) | Ambos estavam **closed, merged=false** na consulta; diffs lidos, não considerados prova de integração. #175 guarda tradução/binding por mapeamento; #176 usa upload direto em vez de marcar CPU-modified | Fontes de ideias, não "ganhos já entregues". Binding cache não é set persistente: buffer pode ser substituído sem remap. Upload exige versão/payload correto, nenhum dado GPU vizinho perdido e ordem do T4.2; comparar backend e ponto exatos |
| [Cache de pipelines, `077e455c`](https://github.com/zortos293/Lichii/commit/077e455c85) | O hunk desse commit só remove a restrição de trap prefix; nosso `GenericEnvironment::CanBeSerialized` já usa `!has_unbound_instructions` (`shader_environment.cpp:243-245`). Mesh precisa de G1, estado e serialização próprios | Não importar novamente essa remoção nem presumir que a linha entrega cache mesh. Investigar stutter com ambiente/key completo e invalidar formato quando o dado serializado mudar |
| [Afinidade experimental, `8f808165`](https://github.com/zortos293/Lichii/commit/8f80816581d6ae9e083c49c46c8e138032c66446), [P/E, `9fa4a71f`](https://github.com/zortos293/Lichii/commit/9fa4a71fa051aa857e2d8f370aa31739a4f062c2) | Pin físico de frente/trás não é a mesma coisa que escolher P-cores em CPU híbrida. O 5700X não é híbrido; não há ganho P/E esperado, mas o experimento de isolamento físico é outro | Opcional, por topologia, sem nome de jogo e desligado até A/B. Medir custo sobre as threads guest, não só o ganho de uma thread |
| [clang-cl/ThinLTO/PGO, `91d1aada`](https://github.com/zortos293/Lichii/commit/91d1aada6b0d253885d9eafec889349c492d9744) | O release externo usa perfil LLVM/MSVC ABI treinado em Ocarina; nosso CI Windows usa `cl`, Release e LTO off | Encaixa no build, sem redesenhar o emulador. Exige treino próprio representativo FE/Bananza/Ocarina, toolchain/profile compatíveis e comparação separada compilador/LTO/PGO. Não reutilizar perfil externo nem atribuir diferença de build à correção gráfica |

**Perf9 não é uma recomendação em bloco.** A mensagem de `5f6066b` registra vários experimentos, correções e a
remoção/quarentena da sobreposição de DMA MME sem drain, após casos adversários mostrarem produtores ignorados.
Foram inspecionadas as partes selecionadas desse agregador e as rotinas de mapeamento na cabeça fixada, não os
17 caminhos completos. O estado final não deve ser deduzido do primeiro parágrafo do commit. Consumo do ring,
conclusão GPU, publicação de callbacks e alias físico permanecem provas diferentes.

O relato externo de 12–25 → 50–60 FPS não identifica uma causa única. Nesta revisão não foi feita atribuição
causal de FPS a commits, e os percentuais por hot path dos autores não são cumulativos nem previsões para o FE.
Correção gráfica pode **aumentar** o trabalho desenhado e baixar FPS; comparar saúde, resolução e workload (A2/A4).

## 5. Modificação do jogo não é conserto geral do emulador

[`99ac3d5`, Max Resolution](https://github.com/zortos293/Lichii/commit/99ac3d5955f1e7e07e3c07f8b01829e1fe4e3f0b)
adiciona ao `PatchManager` uma alteração de instrução por title/build ID, ligada por padrão e exposta nos Add-Ons.
Isso evita o ramo de resolução dinâmica do jogo; não corrige relógio, query, shading nem coerência. O histórico
também anuncia um mod de Dynamic FPS, que foi triado pela mensagem, sem revisão do diff nesta pesquisa.

Essa abordagem por título **não entra como regra do núcleo do Vibeden** (`AGENTS.md` 4). Se desejada, uma modificação
fica no caminho explícito de mods/handler separado com identidade e build exatos, sem mudar silenciosamente o
padrão. Para o contrato de tempo, continuar a investigação de A4 e localizar o consumidor real. Não usar a imagem
em resolução forçada como evidência de que o renderizador está correto.

## 6. Ordem de adaptação sugerida

1. **Preparar evidência:** log de ABI/erros, hashes e corpus de shaders, configuração efetiva e saúde da sessão;
   assegurar que trabalho rejeitado não seja contado como sucesso. Capturas são diagnósticas e declaram o custo.
2. **Boot/MME:** desenhar K1 com overflow desde o início e K2 com RAM bruta/decodificada/JIT consistentes. São itens
   próprios, sem dependência da implementação completa da arquitetura global.
3. **Capacidade de renderização:** definir a semântica task/mesh G1 e dos programas identificados pelos captures,
   depois escolher a tradução local. Fixtures no lowering e IR/SPIR-V, capabilities e build Windows; manter
   caminhos tradicionais cobertos. A solução externa é referência, não um backend obrigatório.
4. **Correção de imagem:** G3 (clear/query/publicação), ponteiros e bounds, gathers, alinhamento e subgroup segundo
   os programas realmente usados. Diagnosticar a primeira divergência, não instalar um conjunto de hacks visuais.
5. **Desempenho local em paralelo:** misses de intervalos e medição de caches atuais; depois aposentadoria do quad
   buffer, snapshots de mapeamento e pipelines em background conforme o gargalo. Batching/retirada de esperas só
   com os critérios de progresso/queries/coerência de A3–A6. PGO/afinidade são experimentos separados.

Não existe dependência geral "portar tudo do Lichii" nem "resolver todos os problemas antes de medir qualquer
ganho". Cada mecanismo vira item com dono, teste, custo desligado e A/B próprios. Esta pesquisa não altera a
entrega do T4.2 em curso, não muda padrões e não libera o `main` antes do marco já combinado.
