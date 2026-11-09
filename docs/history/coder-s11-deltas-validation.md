# S10-B1, S11, S10-B2 e S10-B3 — entrega sobre d2346cc

Ordem e commits de código: **91e8ebc** (B1), **0456721** (S11), **1f9c7fe** (B2), **c626385** (B3).
Uma mudança por item; nenhum arquivo do buffer cache, regra por jogo ou branch tempo alterado.
Relatos normativos em `native-shader-gaps.md` S10.5 e S11.1; revisão independente e Windows pendentes.

## Ambiente e método

GCC 14.2/C++20, Catch2 3.7.1, Boost 1.83 e fmt 10.2.1 locais, Sirit v1.0.5 (versão do projeto),
spirv-val 2025.1. Dependências locais já disponíveis, como nas rodadas anteriores. O harness IR liga os fontes reais
com símbolos de emulador/backend omitidos, explicitamente visíveis como quedas se alcançados. O de HMMA compila
**todo o backend SPIR-V real** e Sirit, mas também omite o emulador/logger. Não são builds do emulador.

Não houve sanitizer novo: mudanças de tradução/aritmética sem threads ou donos novos; valor, geração/validação do
SPIR-V e comparação por caso foram o foco. Não houve MSVC, renderer/driver Vulkan/OpenGL completo, GPU, jogo,
A/B de custo ou reprodução da queda. GLSL/GLASM: dispatcher e emissor de recusa passaram em `-fsyntax-only`;
nenhum pipeline nesses backends foi executado.

## B1 — leitura Default repetida, Maxwell legado e escala

A guarda aceita a marca interna 0xDEADBEEF além da localização Default; centroid continua recusado no shuffle,
sem downgrade. O novo caso traduz **IPA Maxwell legado com ambiente não nativo**, constrói duas SHFL da mesma
leitura ou de leituras independentes e executa o RescalingPass (o caminho ativado pela escala). Confere as duas
SHFL, duas correções de escala e as marcas, além dos controles centroid/Default existentes. Não executa a escala
num driver nem muda Settings global para fingir uma rodada do jogo.

`ir_suite.sh 'Resolution scaling*'`: **3 casos/32 asserções**. Mutação `repeated-default-refused`, restaurando a
guarda anterior: **1/1 caso derruba por REQUIRE**, controle 0/1, executor 10/10. Receita versionada
`tools/native-shader-harness/s11_delta_mutants.py b1`, com cópia do CPP real e objetos reais restantes.

## S11 — compacto, expansão e backend

Adaptação do Eglantine 78743f3: pseudo-instrução interna, opcode IR TensorMulAdd e uma função SPIR-V compartilhada
por programa. A profundidade é argumento da mesma função, inclusive se o programa contém K=8 e K=16. Nenhuma seleção
por título, flag DLSS ou variável EDEN_NX2_TENSOR foi importada. PT usa compacto; instrução com guarda mantém inline.
Flags do shader declaram lane ID e shuffle. Perfil sem SPIR-V 1.3, sem estágio com subgroup, sem garantia de exatamente 32 lanes
ou com shuffle quebrado recusa explicitamente; GLSL/GLASM também recusam o compacto com mensagem.

O teste IR compara **bits** compacto/inline para .1688/.16816, C e RZ e alias de D com A/B/C. Mantidos os testes
antigos denso/identidade e os fragments medidos no hardware. O interpretador de IR ganhou o novo opcode, mas isso
não é a única prova do backend: `native_hmma.cpp` executa **as instruções SPIR-V emitidas**, incluindo loop, variáveis,
shuffle, FMA e conversões, num interpretador de teste com 32 lanes e operações não reconhecidas recusadas. Oráculo
externo ao emissor: produto de matrizes densas por linha/coluna, entradas distintas, f32 FMA e arredondamento a cada
K=8. Trinta e duas combinações: duas profundidades, C/zero, três seeds finitas e cinco padrões especiais
(subnormais, infinitos, NaN, overflow a infinito e cancelamento sensível à ordem). A convenção de NaN do teste é
0xfe01, a mesma EncodeTestHalf da referência existente; não é garantia de payload de NaN no driver. Os fragments
A/B, o bit de lane, o arredondamento e a ordem das somas são mutados no **emissor real**, não no interpretador. Não é execução em GPU.

- IR + rescaling: **6 casos/2.246.084 asserções**. O novo caso compacto/inline tem 1.485.312 asserções.
- Backend + medida: **4 casos/592.924 asserções**, com escrita dos módulos. Só valor/recusas: 2/2054 sem as 32
  asserções de escrita. **Oito módulos** passaram no spirv-val Vulkan 1.2: dois numéricos SPIR-V 1.3 e seis de
  medida SPIR-V 1.5 (dois sintéticos e quatro das projeções capturadas). Subgroup 32 e vote/shuffle habilitados na medida, como no perfil alvo.
- `inline_words.cpp`: quatro combinações K=8/K=16 × C/RZ. O cabeçalho d2346cc com PT e o atual com P0, normalizado
  somente o campo de predicado para PT, produzem as **mesmas palavras Maxwell**, comparadas integralmente.
- Salt nativo 2→3 neste item (e 4/5 em B2/B3). `GenericEnvironment::Analyze` mistura o salt no hash e
  `FileEnvironment` marca o salt antigo como stale (`shader_environment.cpp:199-203,1102-1104`, conferência estática).
  Evita restaurar o Maxwell inline de caches anteriores; o caminho de cache real fica para o Windows.

Programa **sintético**, sem alegar que seja c2f00/dda00: 372 HMMA K=16, acumulador dependente, inputs por lane e
escritas finais em shared. Mesmo SSA/remoção de identidade/DCE e emissor completo nos dois braços:

| Forma | Bytes SPIR-V | Funções | Calls HMMA | Loops |
| --- | ---: | ---: | ---: | ---: |
| inline, P0=true (aritmética da base) | 8.325.652 | 1 | 0 | 0 |
| compacto padrão | 57.936 | 2 (main + helper) | 372 | 1 |

Redução de **99,30%** no arquivo desta fixture. Não mede tempo de compilação do driver ou execução na GPU e não prova
que a queda foi curada. Receitas e limites em `tools/native-hmma-harness/README.md`.

O desenho `hmma-design.md` (394b98a) chegou durante a execução e foi conferido antes do push. Variante local:
um helper com profundidade constante por chamada atende os dois formatos, em vez de dois helpers separados.
Mantém opacidade no IR, ordem e arredondamento; recusa perfis max=16/64 ou com possibilidade de warp maior,
além de estágio/SPIR-V/shuffle incompatíveis. Sem ABI de host/thread/memória nova.

Os raws de c2f00/dda00 estão no zip, mas não há QMD/cbuf/contexto de memória para medir os shaders **inteiros**.
Também foi medida a projeção de **cada HMMA real**, com operandos originais e sinks shared que mantêm todos vivos:

| Projeção de HMMA do raw | Instruções HMMA | Inline (B) | Compacto (B) |
| --- | ---: | ---: | ---: |
| 296cac2f00 | 36 | 543.744 | 19.036 |
| 296cadda00 | 144 | 2.170.368 | 59.356 |

Esses são trechos com entradas/sinks de teste, sem o controle de fluxo/acessos originais. Não são os tamanhos dos
shaders integrais solicitados no desenho; essa medição permanece pendente de contexto/captura no Windows.
A fixture de projeção recebeu ConstantPropagationPass após SSA, como no frontend real, para eliminar GetRegister(RZ),
com identity removal/DCE em seguida; a tentativa intermediária sem esse passe parou com erro explícito, não contou verde.

## B2 — TEX por ISA, não por um total de valores

No word real `10047b60 40800814 019e11ff`, bit 60 clear, Ra=R16 e Rb=R20, a disposição independente descrita no parecer
(Mesa NAK 06751eb48c6e9cd361721663f79886b4a5825a00) é **xyz em Ra; LOD/offsets em Rb/Rb+1**. O fallback não divide
mais a lista 4+1 pelo total. No teste de valor Ra+3=-99,5, R20=3,25 e R21=0x5e9, a entrega anterior leria LOD=-99,5 e
o word de R20 como offsets (0,0,0); o IR corrigido recebe **LOD=3,25, offsets=(-7,-2,5)**. A atribuição do oráculo usa
esses words/fontes literais, sem chamar a função value()/in_a do lowering. A avaliação para na amostragem IR;
não implementa um sampler fictício nem alega cor de texel na GPU.

Mantido o controle escalar capturado `080b7b60 5080080a 019e01ff`: **xy em Ra; z/LOD em Rb**. As duas formas 3D LL
estão aceitas (não escalar com offsets; escalar sem offsets). Outras generalizações **do fallback** agora recusam
explicitamente até terem prova de layout/representabilidade; não mexeu nos caminhos especializados anteriores.

`ir_suite.sh 'Native 3D explicit*,Native general texture*,Native TEX*'`: **12/476**; **5/5 mutações** finais, controle
0/12. Tentativa intermediária que retirava só a checagem de dimensão **sobreviveu 0/12**: outras guardas/rotas ainda
recusavam as entradas selecionadas. Não conta como kill nem como prova universal de equivalência. Foi substituída
pela retirada da recusa efetiva de scalar+offsets e a seleção completa de cinco foi reexecutada.

## B3 — tabela de verdade independente, duas saídas e alias

O frontend comum forma as comparações horizontais complementares **antes** de combinar cada saída com o acumulador.
As duas saídas são calculadas antes de escrever os predicados. A expectativa do caso antigo foi corrigida; uma tabela
literal de saídas, baseada no contrato OpHSetP2 do NAK, substitui o oráculo que repetia a ordem errada. O teste inclui
o word do parecer `0f007434 30002e66 00b44880`: comparações true/true, P1=false, AND, saídas P2/P3 **false/false**.

A tabela percorre AND/OR/XOR, H_AND ligado/desligado, quatro pares de comparações, acumulador false/true, polaridade,
alias com as duas saídas ou sem alias. Três formas reais: Maxwell legado em registradores (ambiente não nativo), nativo
0x234 e imediato 0x434. Confere todos os predicados e os GPRs fora do scratch. Não ampliou modificadores/FTZ.

`ir_suite.sh 'Native packed half*,Half predicate H_AND*'`: **6/482.701**; caso novo **1/208.301**. Nove mutações:
quatro no CPP comum e cinco nos campos do lowering (compare/combine). Anchors das três de compare corrigidos (D4);
as famílias selecionadas foram reexecutadas, sem repetir o lote S10 inteiro.

## Mutações finais, todas por asserção

Executor comum: protocolo 42/42, **10/10 controles em cada um dos sete grupos**. Controles sem mutação:
B1 0/1; HMMA backend 0/2; HMMA lower 0/1; TEX 0/12; H_AND CPP 0/1; compare 0/5; combine 0/3.
**22/22** mutações finais compilaram e foram derrubadas; crash, exceção inesperada, build falho e seleção vazia não
contam. A mutação intermediária de dimensão do TEX, registrada acima, sobreviveu e não conta nesses 22;
nenhum erro de ferramenta foi contado como kill.

| Item / ID | Casos que derrubam / selecionados |
| --- | --- |
| B1 repeated-default-refused | 1/1 (shared/independent Default) |
| S11 hmma-a-b-fragments-swapped | 1/2 (valor do SPIR-V) |
| S11 hmma-intermediate-rounding-dropped | 1/2 (valor do SPIR-V) |
| S11 hmma-summation-order-reversed | 1/2 (valor do SPIR-V, cancelamento) |
| S11 hmma-row-lane-bit-dropped | 1/2 (valor do SPIR-V) |
| S11 hmma-subgroup-refusal-dropped | 1/2 (recusas do perfil) |
| S11 hmma-compact-default-disabled | 1/1 (compacto/inline) |
| S11 hmma-guarded-helper-enabled | 1/1 (compacto/inline) |
| B2 tex-general-disabled | 3/12 (dois casos 3D + valor ISA) |
| B2 tex-non-scalar-split-four-restored | 2/12 (3D offsets + valor ISA) |
| B2 tex-scalar-split-three | 2/12 (3D escalar + valor ISA) |
| B2 tex-unproved-scalar-offsets-enabled | 1/12 (recusas do fallback) |
| B2 tex-general-lod-reads-offset-value | 3/12 (dois casos 3D + valor ISA) |
| B3 h-and-old-accumulator-order | 1/1 (tabela/word do revisor) |
| B3 h-and-complement-after-combine | 1/1 (tabela/word do revisor) |
| B3 hsetp-second-accumulator-dropped | 1/1 (tabela/word do revisor) |
| B3 hsetp-alias-accumulator-read-late | 1/1 (tabela/word do revisor) |
| B3 hsetp-compare-fixed-geu | 2/5 (compare + combine) |
| B3 hsetp-compare-field-refused | 4/5 (compare/combine/recusas/tabela) |
| B3 hsetp-compare-ordering-flipped | 3/5 (unordered thresholds/compare/combine) |
| B3 hsetp-input-predicate-fixed | 2/3 (combine + tabela) |
| B3 hsetp-combine-dropped | 2/3 (combine + tabela) |

## Regressão e corpus

Caso a caso, binários independentes, `native_shader.cpp` **inteiro**, incluindo seleção explícita dos seis casos hidden
que dependem de fixtures. Não confundir com apenas a tag native-shader, com tests.exe inteiro ou com 355 casos verdes:

| Árvore | Casos | Passam | SIGSEGV do harness parcial | Captura sem directory/fixture |
| --- | ---: | ---: | ---: | ---: |
| d2346cc | 350 | 338 | 6 | 6 |
| final desta entrega | 355 | 343 | os mesmos 6 | os mesmos 6 |

Nenhuma troca de estado em caso antigo; cinco casos novos passam. Os hidden falham em REQUIRE(directory != nullptr),
portanto não exercitam os capturados e não contam como verdes. Sem os seis hidden, são 344→349 casos e os mesmos
seis SIGSEGV. Os dois testes backend e a medida SPIR-V rodam separadamente pelo harness HMMA.
Os SIGSEGV preexistentes são: call/return no frontend, nomes de reconvergência, computed jumps, serialização de
storage pointers, ballot reduction, e tipos blue/alpha de descritor depth-stencil. Não contam como kills.

`native-shader-harness/run.sh`: **3/61** após S11 e no final. Ferramenta de diferença, mesmas opções, corpus novo
`dump ocarina.zip` de **85** programas, digest d55946d5f2dbdc6bed83fdb448cbfb6a550db6ee695a1cdbafb727dabc5395b4:
**79/85 antes e depois**, referência Eglantine 78743f3 **68/85**; nenhuma troca de aceitação por programa. Permanecem
cinco recusas de cancelamento de barreira e uma de ISBERD geométrico/task/mesh. Corpus antigo de 135 não disponível;
não comparar com o log de 71. Aceitação não prova valor nem imagem.

## Achados fora do recorte e pendências

- Com perfil **SPIR-V 1.3**, a fixture de medida com shared memory encontra erro real de spirv-val: o backend lista
  Workgroup entre as interfaces de OpEntryPoint, permitidas aí só Input/Output antes de 1.4.
  `spirv_emit_context.cpp:654` inclui shared_memory_u32 incondicionalmente; isso já existe em d2346cc. Não corrigido;
  a medição final usa o perfil 1.5 declarado acima e os oito módulos finais validam. Não é diagnóstico da queda do jogo.
- Sonda textual dos 66 anchors do runner S10 final: **65 únicos; gather-half-order-swapped tem zero** já na base
  d2346cc. Não alterado nem contado como execução; o lote inteiro ainda para fechado nesse ponto. D3 (largura do
  offset de gather) continua sem prova/alteração. As famílias deste delta são executáveis e foram executadas.
- Windows: build MSVC/tests.exe, interfaces e criação de pipelines reais, logs e imagens do Ocarina, FE, Bananza e
  Pokopia; roteiro em S10.5/S11.1. Nenhum driver, imagem, custo em GPU ou cura de crash demonstrado na nuvem.
