# Lacunas da tradução de shaders nativos (Switch 2 → Maxwell)

Lista viva do que o tradutor (`src/shader_recompiler/frontend/ampere/lower_to_maxwell.h`) rejeita em logs reais.
Uma rejeição de compute pula o dispatch inteiro (`kepler_compute.cpp:192,320`): o efeito some sem erro visível na
imagem. Entra aqui cada padrão novo achado no log, com jogo, cena aproximada, palavras da instrução e contagem.
Correção sempre como regra geral da codificação, com caso em `src/tests/video_core/native_shader.cpp`, nunca por jogo.

## Estado por item

Este quadro é o estado atual; os títulos e o texto das seções guardam o que valia na data de cada uma. As seções de um item ficam
juntas, na ordem em que foram escritas. O que falta rodar no Windows está em `handoff-planner.md` 3, e os pareceres do lote 1
(S3, S5, S9) em `history/reviewer-2026-11.md`.

| Item | O quê | Estado | Seções |
| --- | --- | --- | --- |
| S1 | `RED` com ponteiro uniforme e tipo diferente de U32 | encerrado: aprovado e validado no Windows (`tests.exe "[red-type]"`, FE sem a rejeição; efeito visual não comparado) | S1.1 a S1.5 |
| S2 | `INC`/`DEC` de `RED`/`ATOM` viram leitura no recompilador Maxwell | **aberto**, prioridade baixa; pedido localizado pronto, sem dono | S2.1, S2.2 |
| S3 | forma uniforme `0x8a5` | aprovado (lote 1); falta o Windows | S3.1, S3.2 |
| S4 | rejeição repetida a cada dispatch | **retirado**: a rejeição já era memoizada; os contadores ficaram | S4.1, S4.2 |
| S5 | paridade das formas uniformes e da reserva com o Eglantine | aprovado (lote 1); falta o Windows | S5.1, S5.2; regressão e conserto em `ocarina-plan.md` O0.7 |
| S6 | `IADD3` com imediato sem cópia de sombra | aprovado; falta o Windows | S6.1, S6.2 |
| S7 | os três programas de vídeo do Ocarina | investigação encerrada: a causa da metade preta é o teto de 8 MiB do binding (`ocarina-plan.md` O0.13.10, `gpu-contract-inventory.md` 7.9); grau do S7.1 corrigido em O0.13.11; a sonda `tools/native-s7-probe` não vale como evidência sem reparo | S7, S7.1 |
| S8 | medida de paridade com o Eglantine e o Fritchii | referência; originou S9 e S10 | S8, S8.1 |
| S9 | pacote do Ocarina (PR #87 do Fritchii), famílias 1 a 3 | aprovado (S9-B1 fechado no delta); falta o Windows | S9.1, S9.2 |
| S10 | famílias da cena 3D do Ocarina | aprovado (S10.6); falta o Windows; [D] do anchor `gather-half-order-swapped` com o planejador | S10.1 a S10.6 |
| S11 | HMMA compacto (`hmma-design.md`) | aprovado (S11.2); faltam o Windows e o A/B; a queda do driver no Ocarina **não** vinha deste compute (O0.17.1) | S11.1, S11.2 |
| S12 | formas novas dos jogos de 2026-11-09 | aprovado (S12.5), com a concessão do `CSMTEST` declarada; falta o Windows; ficam de fora a barreira `0x942` e o ISBERD de task/mesh | S12.1 a S12.5 |

## S1. `RED` (0x98e) com ponteiro uniforme e tipo diferente de U32

- **Achado (verificado no log, 2026-11-08):** FE, build `738c32d`, zip `vibeden-logs-20261107-235302`, aos 68,9–70,0 s:
  `Native compute shader rejected: Native shader at 0x19a2865000, instruction 0x80: native global reduction mode
  [ff00798e 00000001 0c10e704 000fe200]`, 32 vezes, cada uma com `Native QMD failed: native shader dispatch skipped`.
  Não apareceu nas rodadas anteriores do FE (`vibeden-logs-20261107-232922`), que ficaram paradas no ponto de medida.
- **Onde rejeita (verificado):** `lower_to_maxwell.h:1367-1384`. O caminho de ponteiro uniforme aceita só
  `(words[2] & ~0xff) == 0x0c10e100`; esta instrução tem `0x0c10e700`. A diferença são os bits 73–74 da instrução
  (`0x600` na palavra 2). Operação (bits 87–89) = 0 (ADD); endereço `RZ` com `UR4`; valor em `R1`.
- **Hipótese a confirmar pelo codador:** bits 73–75 são o tipo do `RED`; o valor 3 seria `F32.FTZ.RN` (soma atômica de
  float em memória global, comum em histograma/exposição automática). O emissor Maxwell (`0xebf8...`) hoje não põe o
  campo de tipo (fica U32), e o caminho sem ponteiro uniforme também exige U32 (`& ~0x03800000 == 0x0010e100`).
- **Pedido (classe localizada; para e reporta se a codificação não puder ser confirmada):**
  1. Confirmar a semântica dos bits 73–75 do `RED` Ampere com fonte verificável (tabela do projeto, desmontador,
     outro caso já traduzido) e o campo de tipo do `RED` Maxwell. Sem confirmação, não traduzir: manter a rejeição.
  2. Traduzir os tipos confirmados que o Maxwell suporta, nos dois caminhos (uniforme e registrador), passando o tipo
     ao emissor; manter a rejeição explícita para combinações sem equivalente (por exemplo operação inválida para F32).
  3. Casos em `native_shader.cpp`: a instrução do log (palavras exatas) traduzida para a codificação Maxwell esperada;
     U32 existente inalterado (`:5362`, `:8911`); combinação sem equivalente continua rejeitada. Mutação: ignorar o tipo.
  4. Os testes de `native_shader.cpp` rodam no `tests.exe` (MSVC); se não houver harness na nuvem, compilar ao menos o
     arquivo de teste com Catch2 se o cabeçalho for puro, e declarar o que fica para o Windows.
- **Validação no Windows:** `tests.exe` com o seletor dos casos novos; uma sessão do FE passando pela mesma cena (o
  usuário andou ~70 s depois de carregar) e conferir que a rejeição sumiu e não surgiu outra. Sem A/B (fora do caminho
  quente: tradução uma vez por shader).

### S1.1 Implementação (codador, 2026-11-08; base `aa9b2ad`)

- **Codificação confirmada, com duas fontes verificáveis (passo 1).**
  - **Mesa NAK** `src/nouveau/compiler/nak/sm70_encode.rs` (`set_atom_type`, ramo SM70–SM89; é a mesma referência que
    `lower_to_maxwell.h` cita): RED = opcode `0x98e`, tipo nos bits **73..76** (campo de 3 bits para esse ramo, 73–75):
    U32 0, I32 1, U64 2, **F32 3**, F16v2 4, I64 5, F64 6; operação nos bits 87..90 (ADD 0, MIN 1, MAX 2, ...). O ramo
    SM90+ (`73..77`, F32 = 9) é outro e não vale para o Switch 2 (Ampere).
  - **kuterd/nv_isa_solver, spec SM89** (gerada fuzzando o `nvdisasm`; é SM89, não SM86/87): RED `modi 1` = bits 73–76
    ("Modifier Group 1": `0000` U32, `0001` S32, `0010` 64, `0011` **F32.FTZ.RN**, `0100` F16x2.RN, `0101` S64, `0110` F64.RN),
    `modi 2` = bits 77–80 (`0111` STRONG.GPU), `E` = bit 72, operação = bits 87–89.
  - **Decodificação da palavra do log** `ff00798e 00000001 0c10e704 000fe200`: palavra 2 = `0c10e704`: bit 72 (E) = 1;
    bits 73–76 = `0011` = **F32.FTZ.RN**; bits 77–80 = `0111` = STRONG.GPU; bits 87–89 = 0 = ADD; bit 91 = 1 (ponteiro
    uniforme), `UR4`. Isto é, `RED.E.ADD.F32.FTZ.RN.STRONG.GPU [UR4], R1`. A mesma decodificação reproduz o `U32`
    existente (`0c10e100`: tipo 0, STRONG.GPU, E). **Limite:** a spec é SM89; o Switch 2 é Ampere (SM87). A
    equivalência é a do ramo SM70–SM89 do NAK e da palavra real do log, não uma medida no chip.
  - **Maxwell:** o campo de tamanho do `RED` são os bits 20–22 (`atomic_operations_global_memory.cpp:204-213`), com
    `AtomSize` U32 0, S32 1, U64 2, **F32 3**, F16x2 4, S64 5; F32 só faz sentido com ADD (`AtomOpNotApplicable`,
    mesmo arquivo) e usa `FTZ`/`RN` (`f32_control`). Os números 0, 1 e 3 coincidem com os do Ampere.
- **Mudança (`lower_to_maxwell.h`, caso `0x98e`):** lê o tipo (bits 73–75), traduz **U32, S32 e F32 com ADD** nos dois
  caminhos (uniforme e registrador) passando o tipo ao campo 20–22 do emissor; U64, F16x2, S64, F64, o valor 7 e F32 com
  qualquer operação que não seja ADD continuam com a rejeição explícita "native global reduction mode". O restante da
  máscara de bits da instrução não mudou (a máscara só ignora os bits 73–75, que agora são lidos). Outros opcodes
  não foram tocados.
- **Casos novos** (`native_shader.cpp`, região `pure-lowering`, tag `[red-type]`): (1) a palavra do log traduzida
  (valor R1, ponteiro copiado para R250/R251, tamanho F32, ADD, `.E`); (2) tipos 0, 1 e 3 no caminho de registrador e a
  palavra U32 inalterada bit a bit; MAX com S32; (3) tipos 2, 4, 5, 6, 7, F32 com as operações 1–7 e EXCH, e o bit 76
  ficam rejeitados nos dois caminhos. Os testes antigos de U32 (`:4190`, `:5361`, `:8911`, `:8954`) não foram alterados.
- **Cloud:** `sh tools/native-shader-harness/run.sh` extrai a região para um TU próprio e compila contra o
  `lower_to_maxwell.h` real: **3 casos / 59 asserções**, passa; contra o cabeçalho **anterior** (`HEAD` antes da
  mudança): 2 dos 3 falham (o terceiro, de rejeição, passa nos dois, por desenho: é a regressão de segurança).
  `sh tools/native-shader-harness/mutants.sh` (executor comum): controles do executor 10/10, controle sem mutação
  0/3; **ignore-type 2/3, accept-any-type 1/3, f32-any-operation 1/3, uniform-path-unmasked 1/3,
  register-path-unmasked 1/3**, todas por asserção. Compilou com `-Wall`; o cabeçalho de produção não é limpo em
  `-Wextra -Werror` no GCC (avisos antigos, fora do escopo).
- **Fica para o Windows:** `tests.exe` com `[red-type]` (compila o arquivo inteiro `native_shader.cpp` e roda o resto
  dos casos nativos, que não rodam na nuvem) e uma sessão do FE pela mesma cena (~70 s depois de carregar o save):
  a rejeição `native global reduction mode` e os `Native QMD failed` devem sumir e nenhuma outra rejeição surgir.
  Se a imagem/efeito (provavelmente exposição automática) mudar, é efeito esperado, não medido.

### S1.2 Conferência do planejador (2026-11-08, árvore `8e07932`, só leitura)

Fiel a S1: o tipo (bits 73–75) vai para o campo 20–22 do `RED` Maxwell, que o recompilador lê como `AtomSize`
(`atomic_operations_global_memory.cpp:203-207`); F32 só com ADD; o resto da máscara inalterado. Duas fontes
independentes para a codificação, com o limite SM89/NAK declarado. Não repeti o harness (contagens coerentes).

**[D] Lacuna preexistente que o S1 alarga um pouco (vira S2):** o recompilador Maxwell troca `INC`/`DEC` de U32, S32
e U64 por uma simples leitura (`AtomOpNotApplicable`, `atomic_operations_global_memory.cpp:115-121`, usado em `:184`),
embora o IR tenha `GlobalAtomicInc/Dec` (`ir_emitter.h:281-282`). O tradutor nativo já aceitava `RED.INC/DEC` U32
(`[merge-red-ops]`); com o S1 aceita também S32. O resultado é um atômico descartado em silêncio (AGENTS 5.1).

### S1.3 Revisão localizada (revisor, 2026-11-08, árvore `c21c7bb`)

**[B1] `4eb543a`: o novo aceite de S32.INC/DEC bloqueia o diff como entregue.** A guarda de
`lower_to_maxwell.h:1372-1389` aceita tipo 1 com operações 3/4 no caminho de registrador e emite
RED.S32.INC/DEC Maxwell. O recompilador lê exatamente tipo/op nesses campos
(`atomic_operations_global_memory.cpp:204-213`), mas `AtomOpNotApplicable(:115-121)` retorna true
para S32 INC/DEC; `GlobalAtomic(:183-188)` então faz LoadGlobal, sem atualizar a memória.
Antes deste diff o tipo S32 era rejeitado. Não é suficiente alegar falta de evidência de uso:
o diff amplia o aceite para uma combinação sem semântica atômica preservada/comprovada na cadeia.

Sondagem dirigida ao ponto concreto: TU temporário gerado pelo extrator existente, mais um único
caso selecionado `[s1-probe]` com palavras S32 de registrador e operações 3/4. Compilado contra o
header real, GCC 14.2.0/Catch2 3.8.1: **1 caso/8 asserções**, passa e confirma que ambas traduzem
com tipo 1 e operação 3/4. A eliminação do efeito na etapa Maxwell foi verificada por leitura,
não execução de GPU. Não foi demonstrado qual efeito uma combinação S32.INC/DEC tem no SM87:
as fontes abaixo são de codificação, não prova de todos os pares tipo/op em hardware.

Requisito para fechar B1: não anunciar suporte novo a essas combinações sem demonstrar equivalência
observável. Pode manter o novo subconjunto sem equivalente rejeitado ou demonstrar/corrigir a
semântica necessária, com teste sensível. Não exige resolver todo S2 nem alterar por passagem os
INC/DEC U32 já aceitos. O S2 legado fica **[D]** como item próprio; sua parcela nova em S32 não é
só deixa. A ausência de shader em logs não transforma uma tradução potencialmente sem efeito em
tradução correta. F32.ADD e os demais pares comprovados não são a causa do bloqueio.

**[D1] Decodificação conferida contra as duas fontes citadas:** Mesa NAK `sm70_encode.rs`,
`set_atom_type` ramo anterior a SM90 (`73..76`, U32=0/I32=1/F32=3), `set_atom_op` (3=Inc/4=Dec),
OpAtom global sem destino (`0x98e`, operação `87..90`); e
[spec RED SM89](https://kuterdinel.com/nv_isa_sm89/RED.html), Modifier Group 1 (4 bits 73–76,
0011=F32.FTZ.RN), grupo 2 STRONG.GPU=0111, operação ADD=000. O quarto bit de tipo continua
rejeitado pela máscara, não é confundido com um tipo de três bits. Na palavra `0c10e704`, tipo=3,
E=1, ordem STRONG.GPU e ADD=0. Maxwell tem tamanho em 20–22 e F32 ADD com FTZ/RN
(`atomic_operations_global_memory.cpp:26-33,68-76,204-213`). Fonte NAK consultada:
[sm70_encode.rs](https://github.com/chaotic-cx/mesa-mirror/blob/main/src/nouveau/compiler/nak/sm70_encode.rs).
Mantido o limite SM89 versus SM87: não houve teste no chip nem execução do shader do log.

**[D2] `27b11a5`: testes/runner aceitos por leitura no escopo coberto**, pendente adaptar a cobertura
ao B1. O harness extrai o texto da região pura e usa o header real; não copia o lowering. Os três
casos/59 asserções e cinco mutações relatados são coerentes, mas só conferem palavras emitidas,
não cobrem o efeito final de S32 INC/DEC. A nova opção warnings do runner comum mantém por default
Wall/Wextra/Werror para os outros consumidores; a lista Wall é explícita só neste harness. Build,
classificação e seleção permanecem; `catch2_executor.py` não mudou. Sem suspeita concreta para
repetir staging/L4 ou os harnesses relatados, conforme Quando testar.

**[D3] `501be05`: relato conferido, sem outro bloqueante.** O tratamento de S2 como prioridade baixa
não vale para a parcela nova apontada por B1. Após fechar B1, Windows: compilar arquivo completo
`native_shader.cpp` no tests.exe, executar `[red-type]` e a seleção nativa restante prevista; FE
na cena do log (~70 s), conferir rejeição F32 e QMD skipped e novas rejeições/imagem. Não afirmar
exposição automática como causa provada. Sem A/B exclusivo: tradução uma vez por shader.

Verificação desta revisão: fontes externas, diff, caminho downstream e a sondagem descrita. Sem
harness completo/mutantes/sanitizers repetidos (relato coerente; dúvida isolada em INC/DEC), sem
MSVC/jogo/A/B. `git diff --check` limpo. Nenhum fonte de produção/teste alterado nesta revisão.

### S1.4 Correção do B1 de S1.3 (planejador, 2026-11-08; classe mecânica: comportamento definido pelo revisor)

`29f34a6`: a guarda do `RED` (`lower_to_maxwell.h`, caso `0x98e`) aceita só U32 (qualquer operação, como antes), S32 sem
`INC`/`DEC` e F32 com ADD; S32 `INC`/`DEC` voltam à rejeição explícita "native global reduction mode", com comentário
apontando para S2. Caso novo no teste de rejeição (`[red-type]`, S32 operações 3 e 4 no caminho de registrador) e
mutante `s32-inc-dec-accepted`. `sh tools/native-shader-harness/run.sh`: **3 casos / 61 asserções** (eram 59).
`mutants.sh`: controles do executor passam, controle sem mutação 0/3, **6 mutações derrubadas** por asserção
(ignore-type 2/3; accept-any-type, f32-any-operation, s32-inc-dec-accepted, uniform-path-unmasked, register-path-unmasked
1/3 cada). Os padrões de `accept-any-type` e `f32-any-operation` mudaram para a guarda nova, com o mesmo efeito.
Fica para o Windows o mesmo de S1.1. Revisão: só o delta (AGENTS 2).

### S1.5 Revisão do delta B1 (revisor, 2026-11-08, árvore `cffe556`)

**[B1] Encerrado: `29f34a6` aprovado no escopo do retorno; S1.4 conferido.** A guarda aceita U32
como antes, S32 exceto operações 3/4 e F32 somente ADD. A comparação das 64 combinações de tipo/op
da guarda anterior e nova só difere em `(1,3)` e `(1,4)`; máscara de flags e emissão de palavras não
mudaram. O teste ampliado exige rejeição desses dois pares no caminho de registrador onde houve
o novo aceite. Não altera o legado U32 nem resolve/reabre S2.

Os padrões de `accept-any-type` e `f32-any-operation` continuam com o mesmo efeito: o primeiro
substitui a rejeição por `if(false)`; o segundo torna suficiente tipo 3, independentemente da
operação. A restrição nova de S32 continua presente no segundo, sem mudar sua finalidade F32.
Conferidos casamento único e substituições no header atual; o mutante novo remove só a restrição
de INC/DEC para S32. O executor comum não foi alterado.

Teste superficial independente: extração da região pura existente e compilação **O2**, GCC 14.2.0/
Catch2 3.8.1, `[red-type]`: **3 casos/61 asserções**, passa. Nenhum fonte/teste alterado na sondagem.
Relato dos seis mutantes conferido por leitura (controle 0/3; kills 2/1/1/1/1/1); não repetidos
mutantes/sanitizers ou rodadas, pois não surgiu suspeita concreta. `git diff --check` limpo.

**[D]** Permanecem os limites Windows originais de S1.1: arquivo completo em tests.exe e FE na
cena da rejeição F32. Nenhum jogo/MSVC/A/B nesta revisão; não há novo pedido de jogo por esse delta
isolado nem requisito de concluir S2 para aceitar a guarda.

### S1.5 (segunda) Validação no Windows (usuário roda, planejador analisa; 2026-11-08)

Build `9ca9341` (inclui `29f34a6`); zip `vibeden-logs-20261108-003452`. MSVC `tests.exe "[red-type]"`: 3 casos / 61
asserções passam. FE, 200 s andando a partir do save, estatística ligada: **0** `native global reduction mode`,
**0** `Native compute shader rejected`/`Native QMD failed`, 0 linhas Critical; dispatches com 0 rejeitados em todos os
relatórios de `Work outcomes`. **Limite:** o log não identifica o shader `0x19a2865000` traduzido; é ausência da
rejeição na sessão (que passou do ponto dos ~69 s da rodada anterior), não confirmação de que esse shader rodou nem
de que o efeito ficou correto. Efeito visual não comparado.

## S2. `RED`/`ATOM` `INC`/`DEC` inteiros viram leitura no recompilador Maxwell

- **Fato (verificado por leitura):** ver S1.2. Vale para qualquer shader Maxwell que use `INC`/`DEC`, não só os nativos.
  Nenhum log mostrou ainda um shader com `RED.INC/DEC` (não há contador).
- **Decisão pendente (planejador, antes de pedir):** implementar `INC`/`DEC` com o IR existente, conferindo a semântica
  de volta ao zero do hardware contra o backend SPIR-V; ou rejeitar de forma explícita no tradutor nativo e contar
  no recompilador. Até lá, prioridade baixa: sem evidência de uso.

### S2.1 Leitura para a decisão (planejador, 2026-11-08, só leitura)

O backend SPIR-V **tem** incremento e decremento atômicos globais de 32 bits: `EmitGlobalAtomicInc32/Dec32`
(`emit_spirv_atomic.cpp:448-454`) e laços CAS próprios para a semântica com volta (`spirv_emit_context.cpp:700-704`,
`:1386-1390`). Logo o `AtomOpNotApplicable` que troca `INC`/`DEC` U32 por leitura (`atomic_operations_global_memory.cpp:115-121`)
não é falta de suporte no backend. **Candidato** ao conserto: deixar `INC`/`DEC` U32 passarem a `ApplyIntegerAtomOp`
(que já chama `GlobalAtomicInc/Dec`, `:44-47`), mantendo S32 rejeitado no tradutor nativo e S64/F32 como hoje.
A conferir antes de pedir: (a) que o índice 9/10 de `GlobalAtomic32` cai nesses laços CAS e que a volta (`old >= op ? 0 :
old + 1`; `old == 0 || old > op ? op : old - 1`) é a do Maxwell; (b) os outros backends (GLSL/GLASM) ou a recusa explícita
neles; (c) teste no `ir_suite` (IR com `GlobalAtomicInc32`) e um caso de semântica com volta numa máquina de teste.
Continua prioridade baixa: é uma correção geral do recompilador sem jogo que mostre o efeito; fica pronta para
virar pedido localizado quando houver espaço.

### S2.2 Pedido ao codador (planejador, 2026-11-08; classe localizada)

Fazer as conferências (a)–(c) de S2.1 e, se confirmadas, deixar `INC`/`DEC` U32 passarem a `ApplyIntegerAtomOp`
(remover U32 de `AtomOpNotApplicable` para essas operações). S32 continua rejeitado no tradutor nativo (S1.4); S64 e F32
como hoje. Se (a) mostrar volta diferente da do Maxwell, ou (b) um backend sem suporte, parar e reportar em vez de
mudar. Testes no `ir_suite` (IR com `GlobalAtomicInc32`/`Dec32`) e um caso de semântica com volta numa máquina de teste;
mutação que volte a trocar por leitura. Windows: `tests.exe` e o FE e o Bananza abrindo (sem A/B: tradução uma vez
por shader).

## S3. Forma uniforme `0x8a5` (`UIMAD.WIDE.U32` com imediato) rejeitada

- **Achado (verificado no log, 2026-11-08):** Ocarina, build `7c6b6b5`, log `eden_log.txt` avulso: `unsupported native
  opcode`, sempre `0x8a5` com o imediato `0x88888889` (constante mágica de divisão por 15), em 7 shaders de compute
  (`0x296c4bd700`, `...c2f00`, `...c7500`, `...d2d00`, `...dda00`, `...e2400`, `...f3200`); **26.624 rejeições** entre 14,7
  e 73 s (o log só mostra as 32 primeiras e depois 1 a cada 1024), e o mesmo número de dispatches pulados.
- **Onde (verificado):** a tabela conhece `0x8a5` (`ampere_isa_table.h:347`), mas o bloco que reescreve aritmética uniforme
  como a forma vetorial (`lower_to_maxwell.h:305-317`) cobre `0x2a4`, `0x8a4`, `0x291`, `0x891`, `0x290`, `0x890`, `0x292`,
  `0x892`, e não `0x8a5`. A forma vetorial `0x825` já é traduzida (`:883`).
- **Referência (lida):** Eglantine `78743f3` e Fritchii `f66ea63` incluem `0x8a5` no mesmo bloco, mapeado para `0x825`
  (Eglantine `lower_to_maxwell.h:325-363`), e na lista de uso do banco uniforme (`:229`). Eles também cobrem `0x896` e
  `0x4a4` e variantes com guarda; fora do escopo deste item.
- **Pedido (classe localizada):** acrescentar `0x8a5 → 0x825` ao bloco e à lista de uso do banco uniforme, conferindo que o
  par de destino `URd:URd+1` mapeia para registradores consecutivos (`uniform_register`) e que o imediato vai intacto.
  Teste em `native_shader.cpp` com a palavra do log (`060478a5 88888889 0f8e003f 002fc600`), provado no IR (o par alto e
  baixo do produto mais o somando), mais a rejeição que continuar valendo; mutação que troque o mapeamento. Harness:
  `ir_suite.sh` e os mutantes de IR.

### S3.1 Entrega (codador, 2026-11-08; base `fec2741`, commit `f58d273`)

- **Feito:** `0x8a5` entra no bloco de reescrita uniforme de `lower_to_maxwell.h` (mapeado para `0x825`, mesma forma do
  Eglantine `78743f3`; nenhuma outra forma uniforme foi importada) e na marcação do banco uniforme (destino em par,
  fonte `a`, par do somando; o `0x825` já recusa os modos que não implementa). Um guarda uniforme em `0x8a5` é
  **recusado com mensagem** (`native uniform wide multiply mode`), como o `0x2a5`, porque a forma vetorial leria o guarda
  como predicado vetorial. O par `URd:URd+1` mapeia para registradores consecutivos para destino par abaixo de UR16
  (`uniform_register`); o imediato vai intacto em `words[1]` (verificado pelo teste).
- **Testes (`native_shader.cpp`):** a palavra do log (`060478a5 88888889 0f8e003f 002fc600`) sem somando e com o par
  `UR8:UR9`, sobre 6 valores de borda de `a` (e 6x3 do somando), conferindo `UR4:UR5` e que `UR6` não muda; e a recusa
  do guarda. `ir_suite.sh 'Native uniform wide*'`: 3 casos / 2939 asserções (inclui o `0x2a5` existente). Regressão:
  spec padrão do `ir_suite.sh` 12 casos / 729; `Native uniform*,Native scalar*` 46 casos / 18174.
- **Mutações (`ir_mutants.sh`):** 10 aplicadas, compiladas e derrubadas, controle 0/11. Novas: `uimad-imm-not-lowered`
  (2 casos), `uimad-imm-register-form` (1), `uimad-imm-guard-accepted` (1). Controles do executor 10/10.
- **Não coberto:** o uso do banco uniforme estendido (destino/par em UR16+) não é simulado pela máquina do teste; é a
  mesma lógica do `0x2a5`, mas só o Windows (Ocarina) a exercita. Guardas, `0x896` e `0x4a4` seguem como antes.
- **Windows:** o Ocarina deve deixar de logar `unsupported native opcode ... 0x8a5` para os 7 shaders; se aparecer
  outro opcode, é o próximo item. FE e Bananza abrindo (o bloco de reescrita é compartilhado; sem A/B, tradução
  única por shader).

### S3.2 Delta do B1: par UR62:UR63 (codador, 2026-11-08)

Base `d951724`; revisar só o B1 da seção 2 da fila e o que este delta toca. O somando e o destino do `0x8a5`
passam a mapear ambas as metades a partir do par uniforme original: UR62 é R182, UR63 é RZ. A metade alta do somando
lê zero; a metade alta do destino é calculada em scratch R240 e descartada (mantendo o cálculo de carry, quando
pedido). As formas vetoriais conservam o mapeamento consecutivo. Não se ampliou a aceitação de outra forma.

**Valor errado anterior:** `a=0`, UR62=0, R183=`0xdeadbeef`, somando UR62:UR63 e destino UR4:UR5 produziam
`0xdeadbeef00000000`, em vez de zero. Como destino UR62:UR63, o resultado alto sobrescrevia R183 indevidamente.
O teste versionado `Native uniform wide immediate pairs map UR63 to zero independently of R183` executa o IR real:
fontes UR8:UR9/UR62:UR63, destinos UR4:UR5/UR62:UR63, alias, zeros/valores distintos/overflow, R183 contaminado e
RZ contaminado no avaliador; com e sem spills. Confere valor de ambas as saídas observáveis e fontes preservadas.

**Nuvem:** `ir_suite.sh 'Native uniform wide*'`: **4 casos/3325 asserções**; regressão adjacente uniforme/escalar/
reserva/gather: **54/20216**; `Native wide*,Native immediate wide*,Native integer multiply*`: **6/549064**;
puro `native-shader-harness/run.sh`: **3/61**. IR `-O0`, puro `-O1`, mesma configuração local de S5.2.
Correção/teste `f9c8d98`. `ir_mutants.py uniform-wide-source-high-consecutive uniform-wide-dest-high-consecutive`:
**2/2** compiladas e derrubadas por asserção, cada uma só pelo caso novo; controle **0/20**, executor **10/10**.
As mutações restauram separadamente a leitura de R183 como metade alta e a escrita consecutiva no destino.

**Limites:** sem novo sanitizer, suíte inteira, MSVC, jogo ou A/B; custo no tradutor fora da execução por draw.
Build Windows e `tests.exe "[native-shader]"` pendentes; gates visuais anteriores preservados, sem alegar cura do Ocarina.

## S4. Rejeição de shader nativo repetida a cada dispatch (retirado, S4.2)

- **Achado:** as 26.624 rejeições de S3 são ~500 por segundo do **mesmo** punhado de shaders. Cada uma passa por
  `rasterizer->DispatchCompute()` até o `Shader::Exception` (`kepler_compute.cpp:319-330`). Hipótese forte para as
  congeladas periódicas do Ocarina (O0.3): o trabalho de traduzir e rejeitar o shader é refeito a cada dispatch.
- **Pedido (classe localizada):** confirmar no código onde a exceção nasce (o `compute_cache` em
  `vk_pipeline_cache.cpp:630-636` guarda a chave antes de criar o pipeline, então a repetição deve vir de antes, por
  exemplo da montagem do `ShaderInfo`/tradução nativa) e guardar a rejeição por identidade do programa, para que um
  shader rejeitado não seja traduzido de novo; o dispatch continua pulado e contado (nada em silêncio). Teste do que for
  puro; Windows: o Ocarina sem S3 aplicado mostraria a diferença, mas basta conferir que as congeladas somem com S3+S4.

### S4.1 Entrega (codador, 2026-11-08; commit `4b3aba0`): hipótese **não confirmada**, diagnóstico acrescentado

- **Onde a exceção nasce (verificado):** `RasterizerVulkan::DispatchCompute` (`vk_rasterizer.cpp:893`) →
  `PipelineCache::CurrentComputePipeline` (`vk_pipeline_cache.cpp:618`) → `ShaderCache::ComputeShader`
  (`shader_cache.cpp:~150`). Aí o `ThrowIfRejected` (`shader_cache.cpp`, `rejected_shaders`) **já guarda a rejeição por
  endereço e hash dos primeiros 512 bytes**, e relança o erro guardado em cada dispatch; a tradução só volta se uma
  escrita invalida o intervalo (`DropRejections`) ou o prefixo muda. O `compute_cache` de `vk_pipeline_cache.cpp:630`
  nem é alcançado. Logo **não há o que guardar**: o pedido de S4 já está atendido pelo mecanismo existente, e as 26.624
  linhas do log são os relançamentos, não traduções (o contador do `kepler_compute.cpp:319` conta throws).
- **O que sobra por dispatch rejeitado (leitura):** `FlushWork()` e `gpu_memory->FlushCaching()` antes da busca do
  pipeline (`vk_rasterizer.cpp:918-919`), o `MappedPrefix`/`CityHash64` de até 512 B, a trava e o throw/catch com
  `std::string`. Não medi o custo; se as congeladas persistirem com o S3 aplicado, o suspeito é esse trabalho a
  ~500/s (ou a repetição por invalidação), não a tradução.
- **Mudança:** contadores nos caminhos lentos (`shader_cache.cpp`: memo gravado, apagado por escrita, apagado por
  prefixo trocado), log `Native shader rejection <evento> at <addr> (remembered N, dropped by write M, dropped by prefix
  K)`, primeiros 32 e depois a cada 1024. Nada no caminho quente, dono ou lifetime do cache de pipelines intactos.
- **Windows (decide o S4):** com o S3 aplicado a rejeição some; para ver o S4 sem ele, rodar o commit pai do S3 e ler no
  log: `remembered` ~7 (um por shader) = memo funciona, e o resto é custo de relançar; `remembered` crescendo = memo
  sendo apagado (olhar `dropped by write`). Derrubaria a conclusão: um log com `remembered` na casa de milhares.
- **Não compila na nuvem como unidade:** `shader_cache.cpp` só tem sintaxe verificada (`fmt` 9 acusa só `logging.h:92`);
  `kepler_compute.cpp`, `vk_*` não foram tocados.

### S4.2 Decisão do planejador (2026-11-08)

Aceito o achado de S4.1: a rejeição já é guardada (`ThrowIfRejected`), então S4 como pedido não tem o que fazer; os
contadores novos ficam (só caminho lento). Não vale rodar o pai do S3 só para ver `remembered`: o próximo build traz
S3 e decide pelo efeito. Se as congeladas sumirem e não houver rejeição, S4 fecha como já atendido. Se continuarem com
S3, o suspeito passa a ser outro (o `FlushWork`/`FlushCaching` por dispatch rejeitado de S4.1 só vale se ainda houver
rejeição), e investiga-se a partir do log novo.

### S4.2 (segunda) Encerramento (planejador, 2026-11-08, rodada O0.6)

**S4 retirada.** O log de `91e913a` fecha a conta: o memo funciona (a linha de diagnóstico mostra 2 gravados e 2 apagados por
escrita em duas sessões) e as congeladas não dependem das rejeições (ver `ocarina-plan.md` O0.6: atrasos começam antes da
primeira rejeição; p99 igual com 21.504 e com 6.144 dispatches pulados; thread de trás 14% ocupada). O custo por dispatch
rejeitado (`FlushWork`/`FlushCaching`, S4.1) não é mais suspeito de causar as congeladas e não tem pedido. Os contadores do S4 ficam
(diagnóstico em caminho lento).

## S5. Paridade das formas uniformes e da reserva de registradores com o Eglantine

**Evidência (Ocarina, build `9657d6d`, log avulso com encerramento, 2026-11-08):** depois do S3, 4 shaders ainda rejeitados,
**21.504 dispatches pulados** em ~60 s e as mesmas congeladas (máximo de 83–100 ms, 1% low 11–14 FPS):
- `0x4a4` (forma uniforme com imediato) em 3 shaders: `040e74a4 00003c00 0f8e020e 000fc400` (offset 0x4330),
  `040474a4 00003c00 0f8e0208 000fe200` (0x2830), `040474a4 00003c00 0f8e0206 000fc600` (0x3ec0);
- `native register shadowing mode` em `98ce7810 00000020 07ffe0ff 044fe200` (0x60): destino R152, acima da reserva local.
- O memo de rejeição (S4) funciona: 4 lembradas, só apagadas por escrita no encerramento (75,8 s). As congeladas ficam
  enquanto houver dispatch pulado; o custo exato por dispatch rejeitado não foi medido (S4.1 aponta `FlushWork` e
  `FlushCaching` antes da busca).

**Decisão (usuário, 2026-11-08):** implementar de uma vez o que for parecido com o `0x8a5`, em vez de um opcode por
rodada. Base: Eglantine `78743f3` (`lower_to_maxwell.h`), lido como referência; pode ser porte em bloco das partes do
bloco de reescrita uniforme e da reserva de registradores, citando a origem (é a mesma função, não um arquivo novo: o
codador decide entre adaptar e portar, e diz qual).

**Pedido (classe localizada; validação ampla porque o tradutor é compartilhado):**
1. **Formas uniformes:** igualar a lista do bloco de reescrita uniforme (`lower_to_maxwell.h:305-317` aqui; Eglantine
   `:325-363`) e a marcação de uso do banco uniforme (aqui `:134`; lá `:229`), incluindo `0x4a4 → 0x424`, `0x896 → 0x816`
   e as variantes com guarda (`guarded_lea`, `guarded_add`, `guarded_add_no_carry`, saída de predicado do `ULOP3`).
2. **Reserva de registradores:** a fronteira das cópias de sombra. Aqui `reserved_register` vem de `register_limit`
   (`:158`), e R152 já cai nela; no Eglantine é `(uses_uniform_bank ? high_uniform_base : 246) & ~3` (`:255`) e a falha
   de `PrepareRegisterPressure` vira "scratch registers" (`:290-292`). Entender por que a local é mais baixa antes de
   mudar; se a mudança mexer na alocação de registros de todos os shaders, dizer o efeito.
3. **Testes:** as quatro palavras do log provadas no IR (como S3), mais as rejeições que continuarem valendo; os testes
   nativos existentes passando (`ir_suite.sh` inteiro e o `native-shader-harness`); mutações nas formas novas.
4. Se aparecer outra família no meio, pode incluir com o mesmo critério; o que não couber fica listado.

**Windows:** `tests.exe "[native-shader]"`; Ocarina (as rejeições devem sumir e, com elas, as congeladas, se a hipótese
estiver certa); FE, Bananza e Pokopia **abrindo e uns segundos jogando**, porque o tradutor é compartilhado; sem A/B (a
tradução acontece uma vez por shader).

### S5.1 Entrega (codador, 2026-11-08; base `85d624a`; commits `1ea4676`, `17f8e3f`)

**Forma:** adaptação própria; **não** foi porte em bloco. O Eglantine `78743f3` (`lower_to_maxwell.h`) foi lido: o layout
de registradores uniformes dele é outro (UR0–UR21 em R216–R237, altos com base calculada e nova passada), e os testes
existentes daqui fixam o nosso (UR16–UR31 em R200–R215 etc.), então copiar o bloco mudaria o número de registrador de
todo shader uniforme. A origem está citada nos dois commits.

**Passo 1, formas uniformes (`1ea4676`):**
- `0x4a4` (UIMAD com imediato) entra no bloco de reescrita, na marcação do banco uniforme e na lista de guardas (UPn
  trocado para P6 como nas outras). **Mapeado para `0x424`, como na referência.** **RETIRADA (2026-11-08, O0.7):** a primeira
  versão deste item mandou o `0x4a4` para o `0x824` e dizia que "a referência dá resultado errado". Era o contrário: a forma
  `0x4` multiplica `Ra` pelo registrador dos bits 64–71 e **soma o imediato** (`UR14 = UR4 * UR14 + 0x3c00`; o `IMAD.MOV` do
  `0x424` é o caso `RZ * RZ + imm`); a forma `0x8` é a que tem o imediato como multiplicador. O teste da época foi escrito com
  a fórmula errada e o "resultado errado" que ele acusou era o resultado certo. O erro compilou, passou nos testes e
  produziu uniformes errados nos 3 shaders que passaram a rodar (artefato roxo e metade do vídeo preta em `91e913a`).
- **Não importado, com motivo:** `0x896 → 0x816` (aqui o `0x896` tem caso nativo próprio, `lower_to_maxwell.h:2626`);
  `guarded_lea`/`guarded_add`/`guarded_add_no_carry` e a saída de predicado do `ULOP3` (a troca UPn→P6 e o
  `uniform_predicate_bank` daqui já cobrem essas formas pelo mecanismo próprio; o código do Eglantine usa outro esquema
  de guarda, e nenhuma das quatro palavras do log precisa deles). Nenhuma outra família apareceu no meio.

**Passo 2, reserva de registradores (`17f8e3f`), entendido antes de mudar:**
- *Por que a local era mais baixa:* `register_limit` valia **R168 fixo** assim que qualquer UR16–UR62 aparecia, porque o
  mapa coloca UR48–62 em R168–R183, mesmo quando só UR16–31 (R200–R215) eram usados. O Eglantine calcula a base conforme
  os uniformes altos usados; aqui o mapa é fixo, então o ajuste equivalente é a **fronteira = o menor registrador que um
  uniforme estendido nomeado mapeia** (UR62 sozinho: R182; UR48: R168 como antes; UR28: R212).
- *Palavra do log `98ce7810 00000020 07ffe0ff 044fe200`:* é `IADD3 R206 = R152 + 0x20` (destino R206, **não** R152; o
  pedido dizia R152). R206 é UR22. Com a reserva em R168 ela exigia cópia de sombra, que essa forma não tem
  (`native register shadowing mode`); agora passa se o programa não nomeia UR22 ou abaixo. **Não sei qual uniforme o
  shader do log usa** (só tenho a palavra): se for UR22 ou menor, a rejeição continua, e correta. O Windows diz.
- *Efeito na alocação de todos os shaders (dito, não escondido):* só mudam programas que nomeiam um uniforme estendido, e
  só para cima (um registrador entre R168 e a nova fronteira passa a ser usado direto, sem cópia de sombra nem recusa);
  nenhum registrador de uniforme muda de número. Programas sem uniformes estendidos mantêm a reserva. Como o emulador
  traduz com `allow_register_spills`, a reserva é arredondada para múltiplo de 4 para baixo (testado nos dois modos).
- *Rede de segurança:* a marcação do banco é uma lista por opcode, logo um uso que ela deixe passar cairia abaixo da nova
  fronteira e alias um registrador nativo. A tradução anota esse uso (`LoweredProgram::uniform_floor_needed`) e
  `LowerToMaxwell` roda de novo com a fronteira baixada até ele (sempre decrescente, no máximo 48 passadas). **Retirado em S5.2:**
  a sonda anterior não cobriu combinações de fontes estendidas: o curto-circuito pula `c` quando `a` é estendido.
  A afirmação de marcação completa não se sustenta; os 297 casos antigos não exerciam esse caminho.

**Passo 3, testes e mutações (nuvem):**
- Palavras do log provadas no IR: as três `0x4a4` (`040e74a4`/`040474a4`, 3 formas × 36 pares de valores, `UR_d = UR_a * UR_c + imm`
  com volta de 32 bits, destino = multiplicador incluído; corrigido em O0.7) e a `98ce7810` (R206 = R152 + 0x20 ao lado de UR28 = UR4*5). Guarda de
  `0x4a4` para os 7 UPn e a negação (estrutural: o avaliador escalar ignora predicados, como nos outros testes de guarda
  uniforme). Fronteira da reserva por uniforme estendido (UR16, 21, 22, 23, 24, 28, 31, 32, 48) com e sem spills. O teste
  `Native partial gathers respect the extended uniform shadow boundary` fixava R168 para um programa que só nomeia UR62;
  agora fixa R182 e confere que R168 é aceito (mudança de teste consciente, não adaptação para passar).
- `ir_suite.sh` inteiro: **297 casos** rodados um a um contra o baseline (`85d624a`, binário próprio): resultados
  idênticos nos 293 casos antigos (os mesmos 6 saem com código não zero nos dois, por tocarem o backend não ligado na
  nuvem); os 4 novos passam. Spec padrão do `ir_suite.sh`: 12 casos/729 asserções. `native-shader-harness/run.sh`: 3
  casos/61.
- `ir_mutants.sh`: **14 mutações derrubadas** (7 antigas, 3 do S3, 3 de `0x4a4`: sem reescrita, `0x424` genérico, guarda
  ignorada; 1 da reserva: R168 fixo, derrubada por 3 casos), controle 0/18. Uma mutação da reserva ("um registrador alto
  demais") **sobrevive porque a nova passada a corrige**; foi tirada do executor e substituída por uma mutação dupla
  feita à mão (reserva alta demais **e** nova passada desligada), derrubada pelo caso de reserva e pelo de gather. A
  nova passada, sozinha, não tinha teste de repositório nessa entrega; corrigido em S5.2.

**Passo 4:** nada mais entrou. Fora do que coube: as outras formas uniformes do Eglantine (`0x896`/`0x816`, guardas por
código próprio, `ULOP3` com saída de predicado) e o layout de uniformes dele.

**Windows:** build; `tests.exe "[native-shader]"`; Ocarina: as três rejeições `0x4a4` devem sumir; a `98ce7810`
some **se** o uniforme dela for UR23 ou acima (ler o log: se continuar, o motivo está no texto, e a rejeição é então
legítima); FE, Bananza e Pokopia **abrindo e uns segundos jogando** (o tradutor é compartilhado e a fronteira de todo
shader com uniforme estendido mudou); sem A/B. Procurar no log de cada um `native uniform bank register`,
`native register shadowing mode` e `scratch registers`: não devem aparecer onde não apareciam.

### S5.2 Delta do B2: reserva e valores (codador, 2026-11-08)

Base `56eb2f5` (inclui o pedido `6d2711f`); teste/mutações `ce076b7`. Revisar só o B2 da seção 3 da fila e este delta.
**Investigação antes da cobertura:** o `||` em `LowerToMaxwellPass` pula `c`; com UR16/UR48, a primeira reserva é R200,
mas `uniform_register(48)` anota R168 em `uniform_floor_needed`. O fim da instrução recusa e limpa a tradução parcial;
o wrapper refaz o código original com floor R168, inclusive `PrepareRegisterPressure` e suas cópias. Não encontrei
tradução final errada causada pelo curto-circuito/segunda passada: para `UR4 = UR16*7+UR48`, UR16=3 e UR48=5, sai **26**,
e não um valor do registrador geral que compartilha o número R168. Nenhuma mudança de produção foi necessária.
Mantido o caminho real de retry; não se elimina a lacuna do scan escondendo a necessidade da segunda passada.
A afirmação anterior de scan completo foi retirada acima. O0.11 já registra que o braço sem a reserva também ficou preto;
este teste não é diagnóstico visual dos shaders reais do jogo.

**Versionado:** `Native extended uniform reserve retries skipped sources and preserves shadow values`, no arquivo
`src/tests/video_core/native_shader.cpp`, passa por lowering/decoder/tradutor reais e executa o IR. Fontes UR16/UR32,
UR16/UR48 e UR32/UR48, com e sem spills; confere a recusa da primeira passada, resultado 26 antes/depois de acesso
nativo junto à fronteira, fontes intactas, resultado nativo independente na sombra e restauração dos quartets emprestados.

**Nuvem:** `ir_suite.sh 'Native extended uniform reserve*'`: **3 casos/1062 asserções**;
regressão `Native uniform*,Native scalar*,Native extended uniform reserve*,Native partial gathers*`: **53/19830**;
`native-shader-harness/run.sh`: **3/61**. IR em `-O0`, puro em `-O1`; Catch2 3.7.1/GCC 14, dependências locais fora do git,
link local `-no-pie` para o harness de símbolos omitidos. `ir_mutants.py reserve-no-retry reserve-shadow-not-restored`:
**2/2** compilados e derrubados por CHECK/REQUIRE, cada um só pelo caso novo; controle **0/19**, executor **10/10**.
Não se contou falha de build ou de loader como kill.

**Limites:** sem sanitizer novo, suíte inteira, MSVC, emulador, jogo ou A/B (delta só de cobertura; regressão adjacente
executada). O build e os gates Windows anteriores do S5 permanecem; nenhuma confirmação visual alegada. `tempo` intocado.

## S6. `IADD3` com imediato sem cópia de sombra (classe localizada; origem: O0.6)

- **Evidência (log `91e913a`):** `Native shader at 0x296c8c7500, instruction 0x60: native register shadowing mode
  [98ce7810 00000020 07ffe0ff 044fe200]` (e `0x296c0c7500`); 6.144 dispatches pulados em ~110 s. A palavra é
  `IADD3 R206 = R152 + 0x20 + RZ` (opcode `0x810`, `Rd` bits 16–23 = R206, `Ra` bits 24–31 = R152, imediato `words[1]`,
  `Rc` bits 64–71 = RZ). Verificado: `PrepareRegisterPressure` (`register_pressure.h`, `switch (opcode)`) não tem `0x810` e cai
  em `default: result.valid = false`; o chamador recusa com essa mensagem (`lower_to_maxwell.h`, depois de
  `PrepareRegisterPressure`). Os registradores de operando do `0x810` são os mesmos de `0x812`/`0x824`/`0x819` (16, 24, 64);
  o `0x210` (registrador no lugar do imediato, `Rb` em 32) tem a forma de `0x211` (16, 24, 32, 64).
- **Pedido (localizada):** acrescentar `0x810` à lista com os operandos (16, 24, 64) e, por simetria com `0x211`, `0x210` com
  (16, 24, 32, 64) **somente se** a tradução do `0x210` na mesma reserva passar no teste (senão fica de fora e listado).
  Teste provado no IR com a palavra do log **com `allow_register_spills = true`** (é como o emulador traduz,
  `shader_environment.cpp`) num programa que nomeia um uniforme estendido que ponha R206 na reserva (por exemplo UR22 ou um
  de UR32 em diante, como no teste `Native extended uniform reserve stops...`): o valor de R206 depois da instrução, R152
  intacto e os registradores da reserva preservados; uma mutação que tire o caso da lista deve derrubar o teste (AGENTS 5.3).
  Rodar o `ir_suite.sh` inteiro um a um contra o baseline como no S5.1 e o `native-shader-harness`.
- **Não fazer:** mudar a fronteira da reserva de novo, o layout de uniformes ou outras formas de `PrepareRegisterPressure`;
  se outra instrução do mesmo shader falhar depois, é a próxima rodada que mostra (o log só informa a primeira).
- **Windows:** o Ocarina sem `native register shadowing mode` no log; **a metade de cima do vídeo** é o efeito esperado. Se
  ela continuar preta com a rejeição sumida, é shader traduzido errado (não rejeição): parar e reportar com os endereços
  dos shaders que rodam no log.

### S6.1 Relato (codador, 2026-11-09; base `3ed27f9`; `bffb524`)

- **Feito:** `0x810` (operandos 16, 24, 64) e `0x210` (16, 24, 32, 64) entram em `PrepareRegisterPressure`
  (`register_pressure.h`, junto de `0x819` e `0x211`). O `0x210` passou no teste, então foi incluído (a condição do pedido).
- **Teste novo** `Native IADD3 shadows registers above the reserve` (5 formas × o IR real, `allow_register_spills = true`, UIMAD em
  UR16 baixando a reserva para R200): a palavra do log `98ce7810 00000020 07ffe0ff` (R206 = R152 + 0x20), fontes acima da
  reserva com terceiro somando, forma abaixo da reserva com overflow, `0x210` com fontes abaixo e todas acima. Confere o valor do
  destino na sombra, as fontes e todos os registradores abaixo e acima da reserva intactos.
- **Teste existente alterado:** `Native extended uniform reserve stops at the lowest register the program uses` codificava a
  recusa da palavra com spills (`206 < reserva arredondada`); agora a expectativa é `spills || 206 < reserva`. Sem spills a
  recusa continua; com spills a palavra é sombreada, que é o pedido. Nenhum outro caso mudou.
- **Mutações** (cada uma derruba o caso novo por asserção): tirar `0x810` da lista (2 falhas), tirar `0x210` (2), tirar o
  operando 64 do `0x810` (1); controle sem mutação passa (1280 asserções).
- **Regressão:** todos os 302 casos `[native-shader]` rodados um a um contra o binário do baseline (`3ed27f9`): resultados
  idênticos, exceto o caso novo (ausente no baseline) e o caso alterado, que passa nos dois; os 9 que falham ou caem na nuvem
  (símbolos omitidos do link) são os mesmos nos dois. `native-shader-harness/run.sh`: 3 casos/61 asserções.
- **Não rodou:** MSVC, `tests.exe`, o Ocarina (o dump de 135 recusados e o programa `0x296c8c7500` não estão nesta sessão, então
  a medida do `native-lowering-diff` e a palavra seguinte do programa não foram vistas; o log só informa a primeira rejeição).
- **Windows:** o Ocarina sem `native register shadowing mode` no log; se aparecer outra recusa, é a próxima rodada. A metade de
  cima do vídeo não é critério aqui (S7).

### S6.2 Parecer sobre `8afad4f` (revisor, 2026-11-09)

**bffb524 aprovado por leitura, sem [B].** Os operandos 16/24/64 do imediato e
16/24/32/64 do registrador coincidem com os consumidos pelo lowering IADD3. A tabela
existente salva/restaura os quartetos emprestados e mantém os valores nativos nas sombras;
não muda a reserva. Conferidos o caso real R206 e fontes/destinos distintos, preservação
dos outros registradores e recusa sem spills. O ajuste do negativo antigo corresponde ao
novo suporte, não elimina a checagem de valor. Mutações/regressão e reconferência das linhas
de bffb524 no validation-log são relatos conferidos, não repetidos. **[D]** não prova todos
os shaders nem hardware; gates Windows do relato permanecem. Só leitura e diff check.

## S7. Os três programas de O0.11 (`…bd700`, `…c2f00`, `…dda00`): investigação bloqueada, o zip não os contém (codador, 2026-11-08)

Pedido: rodar o `LowerToMaxwell` sobre os programas gravados, listar as instruções traduzidas a partir de 0x4330, 0x2830 e
0x3ec0, executá-las no IR com valores conhecidos e comparar com o Eglantine `78743f3`. **Nada disso foi feito: a entrada não
existe.** Nenhum código de produção, teste ou tradutor foi alterado.

- **Verificado (leitura do zip `dump_zelda_ocarina.zip`, 1564 arquivos, `dump/`):** 135 programas `…_native_<base>_rejected_at_<off>.bin`;
  bases `0x1147cda600`…`0x11f3705e00` (uma execução) e uma única `0x296c8c7500` (o S6, `rejected_at_60`). Não há arquivo com
  base `0x296c4bd700`, `0x296c4c2f00` ou `0x296c4dda00` nem com `rejected_at_4330`/`2830`/`3ec0`. Varredura por conteúdo: nenhum
  dos 135 tem, nos offsets 0x4330, 0x2830 ou 0x3ec0, uma palavra com opcode (12 bits baixos) `0x4a4`. O maior `.bin` tem 46 944 bytes
  (`296c8c7500`), então o conteúdo não pode estar sob outro nome sem ter o `0x4a4` na posição.
- **Causa provável da ausência (hipótese):** o dump grava só programas **recusados**; com o `0x4a4` corrigido (`26fa6b2`) os três
  deixaram de ser recusados e, portanto, deixaram de ser gravados. As rodadas de `7c6b6b5` e `9657d6d` (O0.11) os teriam; este zip é
  de um build posterior.
- **O que destrava (escolher um):**
  1. o `user/dump` das rodadas `7c6b6b5` ou `9657d6d` (`…_native_296c4bd700_rejected_at_*.bin` e os outros dois), que o usuário
     pode ainda ter; ou
  2. um pedido de diagnóstico, **fora do que foi autorizado aqui**: gravar o programa nativo também quando é traduzido (chave
     temporária, desligada por padrão, com destino no doc do item; AGENTS 4 e 5.7), para rodar a rodada atual.
- **Não concluído, sem grau:** não há causa para a metade preta; H1 de O0.11 segue hipótese. Os 135 programas do zip só
  alimentariam esta investigação se um deles fosse um dos três, o que a varredura exclui.

### S7.1 Relato: os três programas de vídeo, lidos e executados no IR (codador, 2026-11-08; base `1ed4a8f`)

Entrada: os três `.bin` do usuário (`…296cabd700_rejected_at_4330` 1.385 instruções, `…296cac2f00_rejected_at_2830` 717,
`…296cadda00_rejected_at_3ec0` 1.172). Pedido: o que cada um lê e escreve, contra o layout NV12 do serviço
(`native_video_layout.h:89-100`: pitch 2048, `chroma_offset = 2048 × 1080`, croma UV intercalado), execução no IR do ponto
antigo ao fim, veredito E1/E2/E3. **Nenhum código de produção, teste ou tradutor foi alterado.** Ferramenta nova, de
investigação e fora do `tests.exe`: `tools/native-s7-probe/` (executor de 32 lanes sobre o `LowerToMaxwell` e o
frontend reais; as fontes e o `run.sh` estão lá, os `.bin` não).

#### Veredito

- **Primeira divergência: não encontrada nos programas.** Nenhum dos três mostra, no que foi executado, um endereço, um valor
  ou uma cobertura que dependa da metade da imagem. Isso **não** isenta a tradução do prólogo (ver limites).
- **E3 (tradução): sem evidência contra, no trecho pedido.** Do ponto antigo até o fim, os três programas lowering→frontend
  →IR sem recusa e sem exceção, e os três executam (bd700 e dda00: sem op de IR fora do modelo; 16 e 4 `STG` por lane, o
  esperado). No `c2f00` (74 instruções nativas, `0x2830`–`0x2c90`) as 128 palavras de saída (4 por lane) **batem com uma
  referência independente do lowering** (ldmatrix ×9, `mma.m16n8k16` ×18 em encadeamento, bias, ReLU), e os dois ponteiros de
  `STG` batem com a aritmética escrita à mão a partir da ISA (abaixo). Sensibilidade: a referência com ReLU removido ou com um
  par de operandos B trocado dá 42/128 e 13/128 (mutação da **referência**, não do lowering; o lowering não foi mutado).
- **E1 (layout NV12): não decidível pelos programas.** Nenhum deles contém pitch 2048, `2048 × 1080` ou `2048 × 540` como
  constante de endereço (as 0x800 que aparecem são o campo de modo do `HMMA`, de `STS/LDS` e de `ULDC`, não endereço). A
  única entrada de vídeo é **uma textura 2D** lida por `TLD` (abaixo); o layout do pool entra só pelo descritor de textura que
  o **jogo** monta a partir de `QueryVideoImage` (`native_video_decoder.cpp:1394-1403`) e pelo cache de texturas. Conferido:
  o serviço grava pitch 2048, croma em `2048 × 1080` e o descritor devolvido diz o mesmo (`native_video_layout.h:89-100`,
  `native_video_decoder.cpp:541-557`); falta ver o que o jogo constrói com isso.
- **E2 (coerência): não sustentada nem excluída.** Os programas não a informam. Se for ela, é classe contrato: paro aqui.
- **Correção a O0.13.1 (verificado nos bytes):** o `0x4a4` do `c2f00`/`dda00` é `UR4 = UR4 × UR8 + 0x3c00` e
  `UR4 = UR4 × UR6 + 0x3c00` (o multiplicador é o campo `64–71`: `0f8e0208` e `0f8e0206`), não `UR4 × UR4`; só o `bd700`
  (`0f8e020e`) é `UR14 = UR4 × UR14 + 0x3c00`.

#### O que cada programa lê e escreve (verificado nos bytes)

| | bd700 | c2f00 | dda00 |
| --- | --- | --- | --- |
| `TLD.LZ` (`0xb66`) | 19, todos a textura 2D de índice `0x16` do banco 0, 4 canais F32 | 0 | 0 |
| `LDG` | 10 de 128 bits por par de registradores + 8 por `UR10` (128) + 2 de 32 | 10 + 12 + 4 de 128, 2 de 32 | 36 + 8 de 128, 2 de 32 |
| `STG` (32 bits) | 16 | 8 | 8 |
| `HMMA.16816.F16` / `LDSM` | 72 / 54 | 36 / 36 | 144 / 108 |
| Ponteiros (`cbuf` banco 0) | `c[0][0x30]` (pesos, 10 `LEA`), `c[0][0x40]`, saída `c[0][0x10]` | `c[0][0x20]`, `c[0][0x30]`, `c[0][0x10]` | idem |

- Só o `bd700` toca o vídeo: as 19 leituras são `texel fetch` (inteiro) em **uma** textura; o `c2f00` e o `dda00` só leem
  buffers (`LDG`) que os passes anteriores escrevem, e escrevem outros. Leitura (hipótese, sem grau de medida): uma rede pequena em três passes (matrizes `HMMA`,
  bias e ReLU `HFMA2`, pesos por `LDG`), não uma conversão de cor.
- **Executado no IR, só `bd700`, amostras de 30 `ctaid.x`** (as colunas 0 e 59 das 15 linhas): `ctaid.x` mapeia para tiles de
  32 × 72 pixels em 60 × 15, com `x = 32·(ctaid mod 60) + …` e `y = 72·(ctaid div 60) + …`; os `TLD` ficam em
  `x ≤ 1919` e `y ≤ 1017` (a warp 0 só vê as 10 primeiras linhas de cada tile). Os `STG` avançam **0x10E000** por linha de tiles
  (`= 72 × 15.360`; `15.360 = 1920 × 8` é o passo de linha do buffer de saída, RGBA16F) e **0x200** por coluna, regulares nas 15
  linhas, sem salto nem repetição ao passar da linha 7 (`y = 504–576`). O `0x3c00` do `0x4a4` é, portanto, um passo **de
  elemento** (×2 bytes = `0x7800`) na cadeia de ponteiro de saída, não uma linha do pool.
- **Cadeia de ponteiro de saída do `c2f00` (aritmética da ISA, conferida contra os endereços do IR):**
  `UR4' = UR7 + (UR4 × UR8 + 0x3c00)` (`0x4a4` + `0x290`), `UR8 = (UR4' << 1) + UR14` (`0x291`, ULEA, que o lowering mapeia
  para LEA: `lower_to_maxwell.h:349`), `UR10 = UR11 + 0x7810`, `UR10 += UR14`, `UR11 = UR15 + CC`; cada `STG` é
  `[UR + R68/R69]` com o deslocamento de 32 bits em `R68`/`R69`.

#### Observação sobre a borda de ~51% (hipótese, medida do usuário ±1%)

Em O0.13.3 a borda fica em ~50,7% da altura (±1%), ou seja, linha ≈ 547 ± 10 de 1080. Os tiles do `bd700` terminam em linhas
múltiplas de 72 (504 = 46,7%, 576 = 53,3%): **uma causa alinhada a tile (workgroups não despachados ou saltados) ficaria a
4–6 pontos da borda medida**. Uma causa por linha de pixel ou por byte do pool em torno da linha 540 (`2048 × 540 = 0x10E000`,
a metade da luma) cabe na medida. É indício contra "dispatch parcial", não prova; depende de a medida ser tão boa quanto dito.

#### Limites e interferência desta investigação (AGENTS 5.9)

- **Só o trecho `0x2830`–`0x2c90` do `c2f00` tem oráculo independente.** O prólogo dos três (onde estão as 19 leituras, as
  divisões por 9/15/72 por multiplicação mágica e `F2I.U32.TRUNC` de `i × 1/72`) foi lowering+IR **sem** oráculo nativo:
  só se sabe que traduz e que dá coordenadas regulares. `bd700` e `dda00` não têm referência no trecho final.
- Valores sintéticos: registradores e uniformes distintos, `cbuf` = `0x1000·banco + deslocamento`, `LDG`/`TLD` devolvem
  constantes, **uma warp**, sem barreira nem memória compartilhada entre warps, `ctaid` único por rodada, `HMMA` com meios
  exatos pequenos (a ordem de arredondamento do FP16 **não** foi exercitada). `CALL.REL.NOINC`/`BRA`/`EXIT` não foram
  executados; pela leitura, `@P0 CALL +0x10` sai para o `EXIT` e o `BRA` fecha o laço em `0x1630`.
- **Eglantine `78743f3`: não comparado nesta rodada.** O handoff do codador já registra que ele recusa o `HMMA`.

#### O que derrubaria e o que decidiria

- A conclusão "sem divergência no trecho" cai se um oráculo nativo do prólogo (ou a referência do `bd700`/`dda00`) divergir do IR.
- Para escolher entre E1 e E2 sem mais código de tradução: (1) uma linha de log, desligada por padrão, com o tipo de pool,
  as dimensões e o descritor devolvido, e o endereço/pitch da textura que o jogo cria; (2) A/B pulando só o `bd700`, só o
  `c2f00` ou só o `dda00` (qual deles escreve a borda); (3) captura do buffer `c[0][0x10]` de cada passe; (4) captura do
  frame sem escala, para medir a borda em linhas. Itens (1) e (2) são chaves de diagnóstico: decisão do planejador.

## S8. Paridade do tradutor nativo com o Eglantine no Ocarina (planejador, 2026-11-08; medido na nuvem)

**Evidência:** zip `dump_zelda_ocarina.zip` do usuário (build atual, `user/dump` do Ocarina): 135 programas nativos
recusados, quase todos gráficos (bases `0x1147…`–`0x11f3…`), mais o `0x296c8c7500` do S6. Os três shaders de vídeo do S7
não estão nele (o dump só grava o que é recusado, e no build atual eles passam): para eles, ver S7.

**Ferramenta nova:** `tools/native-lowering-diff/run.sh <dump> <src de referência>` compila o nosso
`lower_to_maxwell.h` e o de um fork e roda os dois sobre cada programa recusado. Diz quem aceita e por que recusa;
**aceitar não é traduzir certo** (AGENTS 8). Referência usada: Eglantine `78743f3`.

**Resultado (medido, uma rodada, determinístico):** o nosso aceita **0 de 135**; o Eglantine aceita **93**. Os outros 42 o
Eglantine recusa só com "native program has no unconditional EXIT" (provável efeito de o dump gravar uma janela do
programa, não falta real; a conferir). Os 93 que só o Eglantine aceita, pelo nosso motivo de recusa:

| Nosso motivo | Programas |
| --- | --- |
| `native IPA interpolation mode` | 25 (50 no total, contando os 42) |
| `native extended integer comparison` | 23 |
| `unsupported native opcode` (`0x81a` em 23, `0xb07` em 6, no total) | 21 |
| `native register shadowing mode` (inclui o S6) | 8 |
| `native swizzled add mode` | 5 |
| texture gather, geometry ISBERD (2 cada); uniform shift, texture mode, texel fetch, shared increment, packed half predicate, global store width, float-to-integer (1 cada) | 11 |

**Leitura:** o jogo do Ocarina (depois do título) depende de shaders gráficos que o nosso tradutor recusa em massa; a
tela preta com só a legenda (O0.9) é coerente com isso. O tradutor do Eglantine é bem mais completo para esses programas,
mas não é um bloco independente: os dois arquivos divergem muito, e o deles emite formas que o frontend Maxwell deles
lê de um jeito próprio (comentário em `lower_to_maxwell.h:57` de lá). Trocar o arquivo inteiro mexe na tradução de todos
os jogos e não cabe na exceção de porte em bloco (AGENTS 4, condição 2).

**Proposta (para o usuário decidir):** portar por família, na ordem da tabela, usando a ferramenta como portão: cada
família entra quando o diff mostra que o nosso passa a aceitar os mesmos programas que o Eglantine, com teste no IR da
palavra real de um deles, e o FE, o Bananza e o Pokopia abrindo sem regressão (o tradutor é compartilhado). Começar por
IPA (50 programas), comparação inteira estendida (23) e `0x81a`.

### S8.1 Comparação com o Fritchii (planejador, 2026-11-08)

`tools/native-lowering-diff` com o Fritchii `f66ea63` como referência, no mesmo dump: aceita **91 de 135** (o Eglantine,
93; a diferença são os 2 de texture gather, que o Fritchii ainda recusa). Os motivos que ele resolve são os mesmos da
tabela de S8. **No tradutor, Fritchii e Eglantine estão praticamente empatados**; a fama de rodar melhor o Zelda não vem de
uma cobertura de shader maior que a do Eglantine.

**O que o Fritchii tem de específico para o Ocarina:** o commit `c9ebb5c3` (PR #87 do Zortos/Lichii, "boot and render the
green-hat kid adventure", 2026-11-05), 34 arquivos, +1074/−158: o `WaitIfEqual64` (já temos, K1), ~210 linhas em
`lower_to_maxwell.h` (ISETP.EX com acumulação, sombra de ALD/FADD/FMUL/FFMA em registradores altos, RED F32 global com
deslocamento com sinal, UMax32 global, **IMAD uniforme com imediato no somando**, mínimos de warp com sinal, F2I negado,
F2IP U8, shifts de 64 bits, CALL.REL.NOINC na captura), +28 em `register_pressure.h`, atômicos no backend SPIR-V, um ajuste
no buffer cache, além de ferramentas de captura. É o pacote focado no Ocarina, com testes próprios
(`ampere_lowering.cpp`, `ampere_fast_fusion_logged.cpp`).
- O Fritchii **não** tem o conserto do contador de oclusão (7.5): `EndPendingOperations` continua com `CounterReset`
  (`vk_scheduler.cpp:847-848` de lá).
- O contador do convidado a 31,25 MHz para Switch 2, outro item do Fritchii (`0218eacf`), já existe aqui
  (`svc_info.cpp:225`).

**Proposta revista:** começar a paridade pelo pacote do PR #87 (partes de shader, `register_pressure.h` e backend
SPIR-V; o kernel já está feito), por ser limitado e feito para o Ocarina, medindo com a ferramenta quantos dos 135 passam
a ser aceitos. Depois, o que ainda faltar (IPA é o maior bloco e não está no PR #87) vem do Eglantine por família.

## S9. Pedido: pacote do Ocarina do PR #87 (Fritchii `c9ebb5c3`) no tradutor nativo (planejador, 2026-11-08)

**Encaixe na meta 0 (`architecture-plan.md` 0):** cada forma de instrução é uma regra geral da ISA, no contrato
responsável (o tradutor nativo), com teste próprio e efeito conhecido, e vale para todo jogo que usa a forma, nunca
pelo nome do jogo. Para o efeito ficar conhecido e o resto protegido, cada família entra assim:
1. **Mudança localizada:** só o caso da forma no tradutor (`lower_to_maxwell.h`, `register_pressure.h`, `program_capture.h`)
   e, se a forma precisar, a emissão no backend SPIR-V. Nada de reestruturar o arquivo.
2. **Efeito conhecido:** `tools/native-lowering-diff` antes e depois, no dump do Ocarina (S8), diz quantos dos 135
   programas passam a ser aceitos e por qual motivo deixam de ser recusados; o número vai no relato. Aceitar não é
   traduzir certo, então:
3. **Testes que protejam o resto:** para cada família, um caso em `native_shader.cpp` com uma palavra real do dump,
   provado no IR (valor, não só codificação) e **com valores que distinguam operandos** (lição do `0x4a4`); a rejeição que
   continuar valendo; mutação que troque operandos ou retire o caso. `ir_suite.sh` inteiro e `native-shader-harness`
   passando.

**Escopo (do PR #87, lido no Fritchii `c9ebb5c3`):** ISETP.EX com acumulação sem estragar predicados de entrada;
sombra de registradores altos em ALD/FADD/FMUL/FFMA; RED F32 global e deslocamento com sinal; UMax32 global; IMAD
uniforme com imediato no somando (conferir contra o nosso `26fa6b2`); mínimos de warp com sinal; F2I negado (`-|x|`);
F2IP U8; shifts de 64 bits (USHF/SHF.R.U64); CALL.REL.NOINC na captura; USEL com guarda UPn; UBREV/UFLO/UPOPC com todos
os registradores uniformes. Porte das partes que faltam aqui; o que já existir fica e é citado.
**Fora:** o kernel (`WaitIfEqual64`, já temos), as ferramentas de captura (`vk_frame_dump`, `tools/nx2`), e o ajuste no
buffer cache (`buffer_cache.h`, contrato de memória): ler e reportar o que faz; se um shader do pacote depender dele, parar
e reportar.

**Classe:** localizada por família (o tradutor é compartilhado; a validação ampla abaixo cobre isso). Porte em bloco
**não** se aplica (o tradutor é caminho existente de todos os jogos, AGENTS 4 condição 2): adaptar caso a caso, citando
a origem (`c9ebb5c3`) em cada commit.

**Windows:** `tests.exe "[native-shader]"`; Ocarina (título e um trecho de jogo com a chave EOS): comparar contagem de
shaders recusados no log; FE, Bananza e Pokopia abrindo e uns segundos jogando (sem A/B: tradução uma vez por shader).

### S9.1 Relato do codador (2026-11-08; base `fea7d5a`; commits `9b00ca8`, `852f0f9`, `7c0f97d`, ajustes `3195874`, `37381db`)

Fonte lida: Fritchii `c9ebb5c3` (clone esparso, `git show`). Cada família é adaptação ao nosso arquivo, não porte em bloco; nenhum
nome de jogo nas condições. **Medido com `tools/native-lowering-diff`** no dump do S8 (135 programas, uma rodada,
determinístico). "Aceitar não é traduzir certo": o teste de valor de cada família é o que fala de correção.

| Família | Commit | Aceitos antes → depois | O que mudou na primeira recusa |
| --- | --- | --- | --- |
| 1. ISETP.EX com acumulação, 2º destino e combinação | `9b00ca8` | 0 → 0 | "extended integer comparison" 23 → 0; os 23 passam a parar adiante (próximo bloqueio: "uniform-handle texture sample mode", 23) |
| 2. F2I com fonte negada (`-Rs`, e `-|Rs|`) | `852f0f9` | 0 → **1** | "float-to-integer conversion" 1 → 0; o programa é aceito inteiro |
| 3. Sombra de registradores altos em FADD/FMUL/FFMA/ALD | `7c0f97d` | 1 → 1 | "register shadowing mode" 8 → 4 (quatro programas avançam; os que sobram são o S6, `0x810`, mais outros adiante) |

**Total: 0 → 1 de 135 aceitos** (o Eglantine aceita 93). O ganho em aceitação é pequeno porque cada programa tem várias formas
não suportadas em sequência; o progresso aparece no deslocamento da primeira recusa. Estado final das primeiras recusas:
`unsupported native opcode` 25, IPA 25, `uniform-handle texture sample` 23, `swizzled add` 5, shadowing 4, gather 2, ISBERD 2, demais 1.

**Palavras reais usadas nos testes (do dump):** `08f05100` em `0xc0c` (ISETP.NE.U32.EX P0, PT, RZ, UR7, P0, P1; 23 programas);
`00037305 80000013 0021f100` (F2I.S32 R3 = -R19); `22f67a23 01400000 00010021` (FFMA cbuf, destino R246),
`fff47321 000100ff 00000400` (ALD R244:R245), `1de97a20 00c00900 00410000` (FMUL cbuf R233), `14f37621 01001000 00010000` (FADD cbuf R243),
`16ed7421 3f800000 00010100` (FADD imediato R237 = -R22 + 1.0). Verificado: o bit 72 do FADD nega Ra (a primeira versão do teste
esperava `+R22` e a tradução estava certa; o teste é que estava errado).

**Testes e mutações (nuvem):**
- Família 1: 2 casos novos (valor sobre 6 comparações × 3 combinações × sinal × 4 acumuladores × 2º destino × polaridade do
  predicado baixo, 17,8 milhões de asserções; e guarda de execução). 5 mutantes de `ir_mutants.py` (combinação, negação do
  acumulador, operandos trocados, 2º destino, PSETP sem guarda), todos derrubados; controle sem mutação 0/23.
- Família 2: 1 caso (entradas inteiras, -x e -|x|); 3 mutantes (negação ignorada, negação/abs trocados, máscara aberta), todos derrubados; controle 0/22.
- Família 3: 1 caso com 8 formas (5 palavras reais + 3 formas em registrador), um UIMAD em UR16 antes para baixar a reserva a R200;
  5 remoções temporárias de formas da tabela de `register_pressure.h` (a ferramenta de mutantes só altera o `lower_to_maxwell.h`,
  então feitas à mão e desfeitas), todas derrubadas; restaurado, passa.
- **Regressão:** `ir_suite.sh` caso a caso (303 casos; o processo único segfaulta por desenho) contra `fea7d5a`: 293 passavam antes,
  **297 depois (os 293 + 4 novos), nenhuma troca**; os mesmos 6 casos que dependem de símbolos não linkados falham igual nos dois lados
  (139/134, já eram assim). A primeira rodada acusou 2 regressões reais: os casos "extended equality…" e "ordered extended…" afirmavam
  que os bits de acumulador/combinação fossem recusados, que é exatamente a forma que a família 1 aceita. Troquei esses negativos pela recusa
  que continua valendo (`combine = 3`) e acrescentei a guarda ao teste novo; não foi bug de tradução. `native-shader-harness/run.sh` 3/61.
- Teste-only: `ScalarNativeMachine` ganhou `SLessThanEqual`/`SGreaterThan`/`SGreaterThanEqual` (precisei para a comparação com sinal).

**Decisões de desenho:** (1) família 1 só atua quando há bit de acumulador/combinação/2º destino; o caminho antigo (e seus
testes) segue intacto. O temporário de predicado é salvo/restaurado por `P2R`/`R2P` incondicionais, como no Fritchii; as comparações e o
`PSETP` herdam a guarda. (2) família 3: só entraram formas com teste (FADD/FMUL/FFMA registrador e cbuf, FADD imediato, ALD); `0x623`,
`0x820`, `0x821`, `0x423` do Fritchii ficaram de fora por falta de palavra real e de teste.

**O que ficou de fora e por quê (nenhum item abaixo aparece no dump de 135; sem palavra real não há como provar o valor, AGENTS 5.3):**
- RED F32 global e deslocamento com sinal; UMax32 global (atômicos): também mexem no backend SPIR-V (`emit_spirv_atomic.cpp`, contexto), fora do recorte "só tradutor".
- IMAD uniforme com imediato no somando: **já existe** aqui (`0x4a4` → `0x424`, `26fa6b2`; a leitura do Fritchii confere).
- Mínimos de warp com sinal (REDUX); F2IP U8 (`0x243`); USHF/SHF.R.U64 de 64 bits; USEL com guarda UPn; UISETP com guarda UPn;
  UBREV/UFLO/UPOPC com todos os uniformes: não portados. (O "uniform shift mode" do dump, `0x899` com `08001600|…`, é outra forma que a do Fritchii, `08001200|…`.)
- CALL.REL.NOINC na captura (`program_capture.h`): não portado; sem exemplo no dump.
- Ajuste no buffer cache (`buffer_cache.h`, `StorageBufferBinding` com `native_pointer`): **lido, não portado, parado conforme S9**. Para um programa de compute nativo
  ele usa `min(layout, 8 MiB)` em vez de tomar a palavra seguinte ao ponteiro como tamanho, e corta no prefixo mapeado. É contrato de memória (tamanho do binding de storage);
  não verifiquei aqui se já existe equivalente. Nenhum shader dos portados depende dele.
- `0x810` (IADD3 imediato, S6) ainda recusa na tabela de pressão; segue como o S6.

**Windows:** `tests.exe "[native-shader]"` (4 casos novos, 2 ajustados); Ocarina com a contagem de shaders recusados no log (esperado: poucos a menos;
a maior parte ainda para em IPA/`0x81a`/texturas); FE, Bananza e Pokopia abrindo. Não rodei jogo; nada de MSVC (todo o tradutor é header-only e compilou com GCC).

### S9.2 Deltas dos bloqueantes do parecer (codador, 2026-11-08; base `0021fce`; `b1a32f1` S9-B1, `8a46981` O1g-B1)

**S9-B1 (`register_pressure.h`).** Em `PrepareRegisterPressure`, um operando com `count > 1` que cruza fronteira de quartet com algum
componente `>= reserved` agora dá `valid = false` ("native register shadowing mode"). Vale para todas as formas multi-registrador
(ALD, LDSM, HMMA, vetoriais), não só o ALD. Sem alocação contígua entre quartets. A guarda `reg + count > reserved` evita recusar
operandos inteiros abaixo da reserva (que nem precisam de sombra).
- **Teste** ("Native attribute loads refuse shadow ranges that cross a quartet boundary"): sonda do revisor (UIMAD em UR16 → reserva R200,
  vértice R196 impedindo o primeiro empréstimo). Recusados: R207:R208, R206:R208 (3 comp.), R206:R209, R205:R208 (4 comp.), R207:R209.
  Aceitos e conferidos por valor (componentes distintos `0xa040+i`, baixos e vértice intactos): R244:R245 (controle), R204:R205, R204:R207,
  R205:R207, R248:R251, e R195:R196 (cruza R192/R196 mas inteiro abaixo da reserva; só o vértice R246 é sombreado).
- **AGENTS 5.3:** sem a correção o caso falha (5 asserções, as 5 recusas); sem a guarda `reg + count > reserved` falha o caso de R195:R196 (1).
  Restaurado, passa (1237 asserções).
- **Quantas formas já aceitas mudam de resultado: nenhuma medida.** `native-lowering-diff` antes/depois (`0021fce` contra `b1a32f1`) nos dois dumps
  do Ocarina (135 + 85 = 220 programas recusados): listas idênticas, aceitos 1/135 e 4/85 nos dois lados. `ir_suite.sh` caso a caso:
  297 passavam antes, 298 depois (os 297 + 1 novo), nenhuma troca; os mesmos 6 casos de símbolos não linkados falham igual. `native-shader-harness/run.sh` 3/61.
  Em princípio mudam só os aceites que já estavam errados (faixa dividida em dois quartets), que eram os que o ALD produzia; nenhuma outra forma da tabela tem teste que a atinja.
- Não compilou aqui: nada novo (cabeçalhos puros, GCC).

**O1g-B1 (CMake e `native_av1.cpp`).** `externals/ffmpeg/CMakeLists.txt` define `FFmpeg_CI_AV1_PACKAGE` (ON só no ramo `ffmpeg-ci-av1`, OFF no `ffmpeg-ci`),
`externals/CMakeLists.txt` repassa, `src/tests/CMakeLists.txt` define `VIBEDEN_TEST_REQUIRES_AV1_PACKAGE=1` no alvo `tests` só nesse caso (no FFmpeg
de sistema/externo a variável fica vazia, sem macro). Com a macro, ficam como falha o dav1d aberto (com `Description()` contendo libdav1d e os clipes) e a
configuração de hardware dos três codecs VIC. Sem a macro: o decodificador abre ou recusa com `Error()` não vazio; a configuração de hardware de cada codec,
se existir, deve ser bem formada (`pix_fmt != NONE`). Sem skip genérico. Produção e outros pacotes intactos.
- **Como verifiquei os dois ramos:** FFmpeg não existe na nuvem (nem o configure do CMake rodou), então extraí o texto real dos casos de `native_av1.cpp` para um TU
  com stubs mínimos (decodificador configurável, `avcodec_find_decoder`/`get_hw_config`) e compilei com e sem a macro. Sem macro: aberto-ou-com-erro passa;
  fechado sem erro **falha**; sem config de hardware passa. Com macro: fechado falha; sem config de hardware falha; codec ausente falha. **Não verificado:** o ramo
  com macro e dav1d realmente abrindo (decodificar o clipe) nem a ligação CMake (as três variáveis) num configure real; ficam para o build do Windows
  (`tests.exe "[native-av1]"` com o pacote AV1, e uma configuração com FFmpeg de sistema, que não deve falhar por dav1d/hw).

## S10. Pedido: famílias do tradutor para a cena 3D do Ocarina (planejador, 2026-11-09; classe localizada por família)

**Evidência:** log de `f5cb965` (`ocarina-plan.md` O0.13.4): 71 programas recusados; ~9,4 mil draws/s e ~860 dispatches/s caem;
cena 3D preta. Por programa: IPA 28, opcode não suportado 20 (`0x81a`, `0xb07`), amostragem com handle uniforme 9, swizzled add 3,
sombra (`0x810`, é o S6) 3, outros 8.

**Ordem:** S6 primeiro (pedido aberto acima). Depois, uma família por commit: (1) `native IPA interpolation mode`; (2) `0x81a`;
(3) `0xb07`; (4) `native uniform-handle texture sample mode`; (5) `native swizzled add mode`. Referência de leitura: Eglantine
`78743f3` (ou o fork do usuário `xDarkWindx/Eglantine-fook`), por família, adaptado ao nosso arquivo (porte em bloco não se aplica,
AGENTS 4 condição 2). **Não portar** do Eglantine o que liga comportamento por jogo ou por "DLSS" (`kepler_compute.h` de lá,
`EmulatesNativeTensorPrograms`).

**Por família, como no S9:** mudança só no caso da forma (`lower_to_maxwell.h`, `register_pressure.h`, e o backend se a forma
pedir); `tools/native-lowering-diff` antes e depois sobre o dump do S8 (e sobre o `user\dump` novo, se o usuário mandar), com o número
no relato; teste no IR com palavra real e valores que distingam operandos (para IPA: modo de interpolação, perspectiva, centroid/
amostra e o atributo lido); mutação que derruba; `ir_suite.sh` caso a caso contra a base; `native-shader-harness`.

**Parar** ao fim de cada duas famílias, com relato (S10.1, S10.2...) e linha no `validation-log.md`, para o usuário rodar o Ocarina e
mandar a contagem de recusas por motivo do log (é o medidor da cena 3D).

**Windows por rodada:** `tests.exe "[native-shader]"`; Ocarina na cena do jogo (Kokiri Forest) com o log; FE, Bananza e Pokopia abrindo
(o tradutor é comum; sem A/B, tradução uma vez por shader).

### S10.1 Entrega: S6 conferido, IPA e 0x81a (codador; base `f313866`)

**Hashes:** S6 já era `bffb524` (sem reimplementação); IPA **`6b10273`**; SGXT **`2984bc2`**. Uma família por commit,
adaptação própria da referência Eglantine `78743f3`; sem importar lógica por jogo/DLSS. Parada aqui: famílias 3–5 não
foram implementadas e buffer cache/7.9 não foi tocado. A documentação remota do fechamento 7.9 foi preservada pelo rebase.

**Corpus desta sessão:** `dump ocarina.zip` enviado pelo usuário, **85** programas nativos recusados, não os 135 históricos
(arquivo antigo não estava disponível). Mesma ferramenta/opções nas três medições; detalhes, digest, palavras reais,
casos por mutação e resultados por etapa em `history/coder-s10-validation.md`. Não igualar estes números aos do log f5cb965.

| Entrega | Aceitos antes → depois | Primeira recusa / valor protegido |
| --- | --- | --- |
| S6 já presente | 4 → 4, numa retirada contrafactual de 0x810/0x210 | quatro programas avançam com S6; o 296cac7500 sai de @60 para 0x827 @190, outra forma ainda recusada |
| 1. IPA 0x326 PASS/CONSTANT | 4 → 4 | IPA **32 → 0**; varying/PositionW no centro e centroid, Constant/ScreenLinear/Perspective, atributo certo |
| 2. 0x81a SGXT | **4 → 22** | 23 recusas 0x81a desaparecem: 18 programas aceitos inteiros, cinco avançam para outro bloqueio; máscara/extensão com sinal, alias, RZ e sombras |

**IPA precisou ir além de aceitar o campo:** o frontend Maxwell antigo ignorava sample_mode. A localização agora
atravessa o IR e a correção de perspectiva lê W na mesma localização; flags novas só no ambiente nativo, com teste
que preserva o comportamento legado. Vulkan emite `OpInterpolateAtCentroid`, inclusive para FragCoord.w, sem variar
interfaces entre estágios. Quatro módulos reais passaram no spirv-val Vulkan 1.0. Flat não é reinterpolado.
GLSL aceita o varying vetorial, mas **recusa explicitamente builtins centroid** (o compilador GLSL não os aceita);
GLASM recusa centroid nativo. Sem fingir suporte nesses backends. Vulkan/driver ainda precisa ser confirmado no Windows.

**Nuvem:** S6 **1/1280**, mutação de retirada conjunta **1/1**, controle 0/1. IPA/front **4/69**; backend real
**2/539** e quatro módulos validados; **11/11 mutações**, controle 0/4 (front) e 0/2 (backend). SGXT **2/128581**, **7/7
mutações**, controle 0/2. Todos os kills por CHECK/REQUIRE, executor comum 10/10 por grupo. Regressão inteira caso a caso:
302 → 305 → 307 casos; os 297 antigos que passavam continuam, os cinco SIGSEGV do harness parcial continuam idênticos;
mais 3 casos novos da IPA e 2 do SGXT passam. **Não** são 307 casos verdes; os dois testes backend novos rodam separados.
Puro 3/61 após cada família. Sem sanitizer novo, MSVC, GPU, jogo ou A/B; nenhuma imagem corrigida foi alegada.

**Próxima rodada Windows:** build e `tests.exe "[native-shader]"`; Ocarina em Kokiri Forest, log com shaders recusados por
motivo/primeira palavra e imagem. Esperado: saírem IPA e 0x81a; aparecer recusa posterior não desfaz o avanço. Comparar
somente logs da mesma rodada/corpus; novos shaders podem surgir. FE, Bananza e Pokopia abrindo e alguns segundos
jogando, pois o tradutor é compartilhado. Conferir criação dos pipelines centroid no Vulkan, imagem/bordas/atributos e
preservação dos jogos já suportados. Guardar `.info`, CSV e `logs -Pack`; o usuário manda a contagem e, se preciso, o
novo dump antes da próxima dupla. Não prosseguir para 0xb07/handle uniforme/swizzled add nesta entrega.

### S10.1.1 Parecer do revisor sobre `25a5642` (2026-11-09)

**IPA `6b10273`: ajustar um [B] no código adjacente. SGXT `2984bc2`: aprovado por leitura, sem [B].**
Entrega S10.1 e `history/coder-s10-validation.md` conferidos; nenhuma alteração de produção nesta revisão.

- **[B] S10-B1 — a escala de resolução perde a localização nova de GetAttribute.** O lowering aceita
  IPA centroid de PositionX/PositionY (atributos 28/29); o frontend põe a localização em flags
  (`load_store_attribute.cpp:168-176`). Com `resolution_info.active`, a tradução executa `RescalingPass`
  (`translate_program.cpp:403-405`). `PatchFragCoord` reconstrói a leitura com
  `ir.GetAttribute(inst.Arg(0).Attribute())` (`ir_opt/rescaling_pass.cpp:84-89`): a nova leitura tem
  `AttributeSample::Default`. No caminho de shuffle de XY, `VisitMark` ainda sobrescreve todas as flags
  com `0xDEADBEEF` (`:55-60`), que também deixa de ser Centroid para os emissores novos. Resultado:
  a localização aceita é trocada silenciosamente pelo centro; até as recusas de builtin em GLSL/GLASM
  podem ser contornadas por essa perda anterior à emissão. Os testes novos usam PositionW e generic84,
  não atravessam o passe e não distinguem esse erro. **Para encerrar:** preservar a localização na
  reescrita de XY e no caminho marcado/shuffle (ou recusar explicitamente a combinação sem suporte),
  com caso que atravesse o passe real, controle Default e sensibilidade à perda da flag. Não exige
  escolher uma representação específica para o marcador de escala.

**Caminho sem sample_mode (verificado):** os campos antes aceitos, 0/4, continuam emitindo os mesmos bits;
sonda C++20/GCC `-O2` sobre o header real atual e o pai de `6b10273`: dez formas (atributos
28/29/31/60/84 × PASS/CONSTANT), listas completas de instruções idênticas. No IR, Default=0 e os dois
argumentos continuam iguais; `Block::PrependNewInst` já usava flags=0. No SPIR-V, a nova função `load`
chama o mesmo `OpLoad` quando a flag não é Centroid, sem acrescentar capacidade/decoração ao módulo;
o dispatcher aceita o argumento `IR::Inst*`. A informação `flat` nova só participa do ramo centroid.
Isto é conferência de código mais o diferencial estreito do lowering, não comparação binária de todos
os shaders/pipelines nem nova execução dos módulos do codador.

**Recusas (verificado por leitura, condicionado a a flag chegar ao backend):** GLSL usa o varying vetorial
em `interpolateAtCentroid` e faz o swizzle depois; Flat fica em leitura normal. Position/PointCoord centroid
lançam exceção explícita; GLASM lança antes de emitir qualquer atributo centroid. O cache OpenGL registra
`Shader::Exception` e retorna falha (`gl_shader_cache.cpp:567-570,623-626`). Rejeitar builtin sem uma receita
comprovada é coerente; aceitar o varying não promete suporte a W centroid. S10-B1 impede afirmar que a
recusa está protegida de ponta a ponta quando há reescrita de XY.

**SGXT (verificado por leitura):** máscara/extensão por BFE na posição zero, largura 0–32, signedness no
bit 73; destino RZ/modificadores não implementados continuam recusados. Os dois operandos escalares são
remapeados pela tabela de pressão existente, sem introduzir faixa vetorial. Casos de valor distinguem
sinal, largura, alias, fonte RZ, sombras e preservação dos demais registradores; não identifiquei mudança
nas formas antigas. As contagens/mutações de S10.1 são evidência recebida, não reexecuções desta revisão.

- **[D] S10-D1 — identidade das leituras no otimizador.** `FoldFPMul32`
  (`ir_opt/constant_propagation_pass.cpp:484-491`) cancela `(v * W_b) * rcp(W_a)` comparando só o atributo,
  sem a nova localização. W_b=0,25, W_a=0,5 e v=12 dariam 6, mas a substituição daria 12.
  **Não é [B] demonstrado no caminho atual:** o FMUL comum usa `no_contraction=true`
  (`translate/impl/floating_point_multiply.cpp:65-70`) e sai antes desse fold; IPA nativa só aceita
  PASS/CONSTANT, não Multiply. Hipótese inicial de regressão nesse encadeamento retirada como bloqueante
  por essa contra-evidência. Antes de ampliar IPA.MUL ou outro produtor desse padrão, conferir também
  flags/operandos na identidade. A reprodução Python foi aritmética/estrutural, não execução do passe IR.
- **[D] S10-D2 — validade estrutural não mede a interpolação no driver.** Os quatro módulos validados e
  o glslang são relatos conferidos, não repetidos; FragCoord.w centroid e criação dos pipelines precisam
  do gate Vulkan/Windows já pedido. Testes diretos dos emissores não cobrem todos os passes anteriores.
  FE, Bananza e Pokopia continuam no lote visual compartilhado; SGXT e o comportamento Default não
  ganharam suspeita de custo que peça A/B exclusivo.

**Validação independente:** diferencial estreito do lowering acima; dez formas centroid também aceitas,
incluindo XY; leitura dos passes/dispatchers/backends/caches e testes. Sonda estrutural Python confirma a
reconstrução Default e a sobrescrita das flags, sem executar IR/GPU. Sem instalar dependências, repetir
harnesses completos, mutantes, sanitizers, corpus, spirv-val ou glslang; sem build/link MSVC/Vulkan,
jogo/A-B. O único aprofundamento foi dirigido às suspeitas de flags e overflow (este último em 7.9.4).
Retorno apenas S10-B1 e o que o delta tocar; S10.2 não foi revisado nesta rodada.

### S10.2 Pedido: todas as famílias restantes numa entrega só (planejador, 2026-11-09; decisão do usuário: testar uma vez)

**Mudança de processo (usuário, 2026-11-09):** sem paradas a cada duas famílias. O codador segue família após família até o critério
de saída abaixo e entrega tudo junto, para uma rodada Windows só. Continua valendo **um commit por família**, com teste de valor e
mutação (AGENTS 5.3), para o `git bisect` apontar o culpado.

**Ponto de partida (S10.1, corpus de 85):** aceitos 22; Eglantine 68. Primeiras recusas que sobram: handle uniforme (a maior),
`0xb07`, sombra (inclui `0x827`), barreira, redução global, swizzled add, e o que aparecer depois de cada uma.

**Referências:** Eglantine `78743f3` e **Lichii `nx2` atual** (`zortos293/Lichii`; no tradutor equivale ao Fritchii real, ver
`future-optimizations-plan.md` 9.1). Rodar `tools/native-lowering-diff` contra as duas.

**Critério de saída (o que vier primeiro):**
1. todo programa do corpus que alguma referência aceita é aceito aqui; ou
2. o que resta precisa de mecanismo fora do tradutor (backend novo, contrato de cache/memória, task/mesh): parar e listar com
   `arquivo:linha`, sem implementar.
Programa que nenhuma referência aceita (inclusive os 17 "sem EXIT" do Eglantine) só entra se for barato e provado; senão vai à lista.

**Não fazer:** buffer cache (7.9 já entregue), lógica por jogo ou por "DLSS" das referências, mudar a reserva de registradores.

**Entrega:** relato S10.3 com a tabela de aceitação por família (antes → depois, contra as duas referências), a lista do que ficou e
por quê, `ir_suite.sh` caso a caso contra a base, `native-shader-harness`, e uma linha no `validation-log.md`.

### S10.3 Relato da entrega S10.2 (codador A, 2026-11-09; base `3151150` = `dev` depois do parecer; 16 commits)

**Classe:** localizada por família, um commit por família, mais o [B] S10-B1 (último commit, não primeiro: o arquivo de teste só
cresce no fim e mover o commit gerou conflito em cadeia; o delta é independente das famílias). Corpus: o mesmo `dump ocarina.zip`
(85 programas, SHA-256 `d55946d5…395b4`). Referências: Eglantine `78743f3` e Lichii `nx2` `a551b80`; as duas aceitam o **mesmo**
conjunto, 68/85. Detalhe (palavras reais, mutações, contagens) em `history/coder-s10-2-validation.md`.

**Resultado: 22 → 79 aceitos de 85** (referências 68). Dos 68 delas aceitamos 66; aceitamos também 13 dos 17 que elas recusam por
falta de EXIT. `ir_suite.sh` caso a caso contra a base: 312 casos na base, 344 agora; **nenhum caso
da base mudou de resultado**, os mesmos 6 que já não passam no harness parcial (5 SIGSEGV de símbolos ausentes + o ballot, 134)
continuam iguais. Os 32 casos novos passam (338 verdes no total). `native-shader-harness/run.sh` 3/61.

| Família (commit) | Aceitos depois | Primeira recusa que sai / valor protegido |
| --- | --- | --- |
| handle uniforme, ARRAY_2D (`0370b8c`) | 22 → 62 | 30 recusas; camada/x/y na ordem do Maxwell TEX.B, tipo 3 |
| `0xb07` FRND com cbuf (`60a9170`) | 64 | modo de arredondamento, banco/offset, abs/neg |
| shift uniforme (`8d2bceb`) | 66 | direção/wrap/palavra, valores 0..40 |
| RED com offset (`608c4e0`) | 69 | offset de 24 bits com sinal, 20 bits no Maxwell; recusa fora disso |
| TLD com offset de texel (`07a8930`) | 69 | TLDS 2D.LZ.AOFFI; 1D/3D/par ímpar/RZ recusados |
| gather: offsets, referência, half (`1e3f6c2`) | 71 | TLD4 com Rb meta, pares F16 por F2F+ISCADD; modo 3 etc. recusados |
| REDUX.MIN/MAX com sinal (`ec2e4fa`) | 71 | inversão do bit de sinal dentro e fora do laço |
| HSETP2 imediato, compare livre (`3aa4ad1`) e predicado/combinação (`79c9db6`) | 71 / 75 | 12 compares; combine/H_AND/predicado de entrada |
| STG de RZ 64/128 (`c0e0098`) | 72 | palavras zero, sem preenchimento de scratch |
| shadowing 0x808/0x827/0x381 (`f3094f5`) e 0x213/0x919/0x807/0x224 (`15f1c07`) | 75 / 77 | tabela de pressão; sem spills continuam recusadas |
| RED uniforme com qualquer operação (`7f0f6b6`) | 76 | MIN/MAX/ADD no ponteiro uniforme |
| LOP3 genérico com saída de predicado (`6e62ad9`) | 78 | P = (resultado ≠ 0), tabela e três fontes |
| TEX geral: 3D LL (`d4f5de3`) | 79 | layout x y z LOD \| offsets e x y \| z LOD; só com offsets ou 3D LL |
| S10-B1 (`0c3b65f`) | 79 | passe de escala preserva o centroid; shuffle + centroid recusa |

**Critério de saída (2):** os 6 programas que sobram precisam de mecanismo fora do tradutor, sem implementação:
- **ISBERD (1 programa, `115bcb3c00`, aceito pelas duas referências):** `lower_to_maxwell.h:1946-1948` só trata vértice de geometria
  (o Ra passa direto). A referência (`Eglantine lower_to_maxwell.h:3577`) lê o ISBERD de task/mesh por uma pseudo-instrução 0xefc0 que
  o frontend precisa consumir: backend/estágio task e mesh que não existem aqui.
- **Cancelamento de barreira (5 programas; 1 aceito pelas referências, `11c9bb5000`):** `lower_to_maxwell.h:3847-4057` (o `0x942` com a
  prova de caminho de saída). A referência trata BSSY/BSYNC/BREAK como no-ops (`Eglantine lower_to_maxwell.h:3497`), sem a prova:
  aceitar sem ela é mudar o contrato de reconvergência do fluxo estruturado, não uma forma nova. Os outros quatro programas as
  referências recusam por falta de EXIT.

**O que não foi feito, de propósito:** TEX geral sem offsets, LL de array/cubo, F16 no TEX, TLD LL, banco descritor secundário no
caminho geral (a referência aceita; a captura não mostra, e dois deles mudariam recusas antigas, que o caso a caso protege).
Nenhum código por jogo ou "DLSS". Nenhuma mudança no buffer cache/7.9 nem na reserva de registradores.

**Mutações:** o usuário pediu uma mutação por família (a que desliga a forma nova), mais uma só quando o teste troca operandos; as
famílias já medidas antes do pedido (handle uniforme, 0xb07, shift, RED offset, TLD, gather, REDUX, STG, e o compare do HSETP) mantêm a
contagem maior do commit. Bateria final, uma só rodada: shadowing 7/7, HSETP 2/2, RED 1/1, LOP3 2/2, TEX 2/2, todas por asserção,
controles 0. Um mutante equivalente identificado e deixado de fora (contagem de dados do LDG). S10-B1: duas cópias mutadas à mão de
`rescaling_pass.cpp` (o runner só muta os headers do tradutor), as duas caem por asserção.

**Mudanças em testes existentes (declaradas):** uma asserção do gather (`depth` não é mais "não suportado": passou a bit 80) e infra
do executor de teste (XOR no warp, comparações de half na máquina escalar). Nenhum teste foi apagado ou enfraquecido.

**Não compila/roda aqui:** MSVC, Vulkan/driver, GPU, jogo, A/B, sanitizers novos. **Aceitar não é traduzir certo** (AGENTS 8): são
testes de valor/IR sobre palavras reais, nenhuma cena foi vista. **Windows (um lote):** build, `tests.exe "[native-shader]"`, Ocarina em
Kokiri Forest com a contagem de recusas por motivo (esperado: só ISBERD e barreira entre as recusas do corpus), FE/Bananza/Pokopia
abrindo; conferir os pipelines centroid no Vulkan (S10.1) e que a escala de resolução não derruba um shader com FragCoord centroid
(nova exceção explícita só no caminho de shuffle).

### S10.4 Parecer do revisor sobre `114be4a` (2026-11-09)

**S10.2/S10.3: ajustar dois [B] novos; S10-B1 continua aberto no delta `0c3b65f`. Todos juntos abaixo.**
Lidos os 16 commits de código de `0370b8c` a `0c3b65f`, relato `6363d85`, S10.2/S10.3 e
`history/coder-s10-2-validation.md`. Nenhum código de produção alterado pelo revisor.

**Referência independente para conferir as suposições de ISA:** Mesa NAK, commit
[`06751eb48c6e9cd361721663f79886b4a5825a00`](https://gitlab.freedesktop.org/mesa/mesa/-/tree/06751eb48c6e9cd361721663f79886b4a5825a00/src/nouveau/compiler).
Consultados `nak/sm70_encode.rs`, `nak/ir.rs` e `nak_nir_lower_tex.c`, com as versões de main comparadas
às versões fixadas nesse SHA nos três arquivos. Trata-se de código de encoder/semântica independente,
não execução do hardware nem uma captura de imagem. Referência de escopo Eglantine `78743f3`, somente leitura.

- **[B] S10-B2 — o TEX geral não segue a disposição não escalar que atribui ao NAK.**
  `lower_to_maxwell.h:2688-2722` junta coordenadas/LOD/offsets numa lista e escolhe Ra com quatro
  valores quando o total passa de quatro, inclusive com bit 60 **clear**. No NAK,
  `nak_nir_lower_tex.c:353-378` põe coordenadas (e array, quando existe) em src0/Ra e
  LOD/offsets/referência em src1/Rb. `try_scalarize_tex`, `:147-185`, só rebalanceia os vetores quando
  src1 está vazio e marca o resultado como escalar; não transforma o caso não escalar 3+2 em 4+1.
  `sm70_encode.rs:2928` codifica a distinção no bit 60. Para a própria palavra capturada
  `10047b60 40800814 019e11ff`, bit 60=0, Ra=R16, Rb=R20: LOD vem de **R20**, offsets de **R21**
  nessa disposição. Sonda O2 no lowering real confirma que a entrega usa **R19** e **R20**.
  São fontes diferentes, não mudança de nome de um temporário. O teste
  `native_shader.cpp:11707-11748` fixa a mesma suposição 4+1; a mutação detecta afastamento dessa
  suposição, não sua fidelidade à entrada nativa. As restrições de total/bit 60 não constituem prova
  da forma aceita. **Para encerrar:** distinguir os layouts por evidência independente e preservar
  cada operando, ou recusar os que não se conseguem representar/provar. Conferir o 3D LL com offsets
  e os demais caminhos aceitos pelo mesmo fallback; usar valores distintos também em Ra+3, Rb e Rb+1,
  com teste sensível a LOD/offsets trocados. O 3D LL escalar 2+2 sem offsets é um controle distinto;
  não deve ser rejeitado só para acomodar o caso não escalar. Não exige uma implementação específica.
- **[B] S10-B3 — H_AND combina o acumulador na ordem errada, e o teste repete essa ordem.**
  O novo imediato `0x434` aceita H_AND e acumulador/combinação arbitrários
  (`lower_to_maxwell.h:658-669`). Os campos batem com `sm70_encode.rs:1476-1484`, mas isso não prova
  equivalência da operação inteira ao frontend Maxwell. O contrato de `OpHSetP2` no NAK
  (`ir.rs:3431-3435`) faz o AND horizontal das duas comparações e sua negação **antes** de aplicar o
  acumulador em cada saída. Aqui `half_floating_point_set_predicate.cpp:55-63` aplica primeiro o
  acumulador em cada comparação, faz AND dos dois resultados e nega esse resultado já combinado
  para a segunda saída. Exemplo: compare low=true, high=true, acumulador=false, AND, ambas saídas
  vivas: NAK exige `(false,false)`; o frontend produz `(false,true)`. XOR também pode mudar a primeira
  saída. Reprodução booleana: **10/24** combinações divergem com H_AND ligado. A palavra variante
  `0f007434 30002e66 00b44880` é aceita pelo lowering real, que emite H_AND=1, AND e P1 como entrada.
  O oráculo novo (`native_shader.cpp:11564-11567`) combina primeiro e nega por último, como a
  implementação; não protege essa obrigação. **Para encerrar:** garantir a semântica nativa nas formas
  aceitas, ou manter recusadas as combinações sem equivalência, e corrigir o oráculo a partir de fonte
  independente. Incluir as duas saídas, AND/OR/XOR, polaridade, H_AND e alias de predicado. Se a solução
  tocar o frontend comum, conferir também Maxwell legado e a forma nativa em registradores já existente;
  copiar o bit ou alegar que o defeito comum era anterior não valida a nova forma imediata.
- **[B] S10-B1 — o delta introduz recusa de Default quando a leitura serve a duas SHFL.** A cópia de
  localização/vertex em `PatchFragCoord` está correta (`rescaling_pass.cpp:92-96`), mas a guarda nova
  em `:63` interpreta qualquer flag não zero como localização sem suporte. Na primeira SHFL sobre
  PositionX/Y Default, `VisitMark` grava `0xDEADBEEF` (`:67`); a segunda SHFL que usa a mesma leitura
  encontra esse marcador e lança a exceção de centroid. É uma entrada sem sample_mode, inclusive
  Maxwell legado, com `resolution_info.active`; antes do delta as duas marcações eram permitidas.
  O caso novo exercita somente uma SHFL. **Para encerrar:** manter a distinção entre localização e
  marcador durante visitas repetidas, preservar o caso Default compartilhado e continuar a preservar
  ou recusar explicitamente o centroid sem downgrade. Cobrir duas SHFL sobre o mesmo GetAttribute e
  duas leituras independentes, além dos controles centroid/Default já entregues. Evidência por leitura
  e reprodução estrutural da condição; não foi executado o passe IR pelo revisor.

**Outras formas e limites conferidos por leitura:** handle uniforme ARRAY_2D leva layer/x/y e o handle
uniforme em posições distintas, com limites de fonte/destino; FRND cbuf usa o mecanismo de cbuf existente;
USHF mantém direção, wrap e palavra, com clamp/wrap compatíveis com `OpShf::fold` do NAK
(`ir.rs:4503-4547`); RED limita a redução do offset de 24 para 20 bits com sinal e preserva operação/tipo.
REDUX signed faz a transformação de ordem via bit de sinal nas lanes ativas e no resultado. STG RZ evita
incrementar RZ por palavra. Os sete opcodes de pressão acrescentados descrevem seus operandos, e o LDG
mantém as guardas de quartet, alinhamento e par de endereço. LOP3 conserva LUT/fontes e a forma sem PAND
com acumulador falso para saída de predicado. Não identifiquei outro [B] nessas famílias nesta rodada;
isso não é prova de todos os programas aceitos nem execução de GPU.

**Restrições relatadas de TEX/HSETP2 (verificado):** o fallback TEX recusa half, dimensão 6, banco secundário,
operandos no scratch e layouts não escalares de até quatro valores; caminhos especializados anteriores
também podem recusar antes de chegar nele. Aceita offsets ou 3D LL, não somente as duas palavras reais:
S10-B2 cobre essa generalização. “LL de array/cubo ficou de fora” refere-se à ampliação desse fallback,
não à remoção das formas especializadas antigas. HSETP2 imediato continua recusando FTZ, abs/neg de A,
campos 64-68, swizzles que não sejam 0/2 e o campo GPR de destino; a retirada do aceite FTZ intermediário
está presente. As doze comparações testadas concordam com a numeração do NAK; a máscara também admite
F/T/NUM/NaN. Restrições de campos não resolvem S10-B3.

- **[D] S10-D3 — offsets de gather ainda pedem prova de largura.** O novo ramo passa os words de offsets
  ao TLD4 comum sem conversão (`lower_to_maxwell.h:2149-2154`). O NAK os empacota em slots de 8 bits
  (`nak_nir_lower_tex.c:295-315`), enquanto `texture_gather.cpp:82-116` extrai 6 bits com sinal por slot.
  Valores no intervalo de 6 bits coincidem, mas, por exemplo, um byte 0x20 seria +32 em s8 e -32 em s6.
  Não foi demonstrado nesta rodada se os dois bits altos são semânticos na ISA usada pelo jogo ou se
  o domínio efetivo os torna redundantes. Os testes novos conferem o registrador dos offsets, não essa
  fronteira por valor. Não elevar a igualdade dos empacotamentos a fato sem essa conferência independente.
- **[D] S10-D4 — runner final não reproduz as três mutações de compare antigas.** Conferência textual
  de todos os anchors de `s10_families_mutants.py`: somente os três de `half-predicate-compare` têm zero
  ocorrências no header final, após `79c9db6`. Não invalida a execução histórica declarada no commit
  intermediário, nem é kill: o runner falha fechado. Atualizar os anchors se a receita deve reproduzir
  o lote final inteiro; explicitar o SHA ao reproduzir as mutações antigas. Não rodei a bateria de novo.
- **[D] S10-D5 — aceitação e Windows.** 79/85, 66/68, os 13 programas além das referências, 344 casos,
  338 verdes e seis quedas são números do relato, não nova medição. Não há corpus/dumps nesta sessão
  para recontar por programa. Os erros de oráculo acima impedem usar o verde como prova de ISA/imagem.
  O0.14 é sobre **3151150, antes do S10.2**; a queda não demonstra regressão das famílias deste lote.
  Não atribuir a ela uma causa sem pilha/primeira divergência. Gates MSVC/driver, centroid e imagem nos
  jogos compartilhados permanecem; esta revisão não libera marco nem afirma correção da cena.

**Critério 2 e o que ficou de fora:** parada de escopo aceita, sem autorizar as aproximações das referências.
ISBERD task/mesh usa pseudo-op `0xefc0` na referência Eglantine (`:3577-3603`); nossa Stage não tem Task/Mesh
e o lowering só permite o passe direto geométrico (`:1945-1952`). Nas barreiras, a referência faz
BSSY/BSYNC/BREAK no-op (`:3497-3502`), enquanto aqui os tokens/prova de caminho fazem parte da reconvergência
(`:3847-4057`). Não portar o no-op como forma local para alcançar 68/68 está correto. A lista individual
de 1+5 programas é evidência recebida; não foi reexecutada. Não está provado que toda solução futura
para os cinco de barreira exija backend novo: ampliar uma prova de caminho pode ficar no lowering,
mas exige conferir o contrato, e não foi autorizado por esta revisão. F16 TEX/TLD LL/bancos e demais
ampliações explicitamente deixadas de fora não ganham suporte só porque há um fallback geral.

**Verificação independente:** leitura dos diffs/relatos/código comum e das fontes acima; sonda GCC 14.2/C++20
O2 com lowering real confirma as fontes do TEX e o aceite/flags de H_AND; reprodução Python booleana e
estrutural de H_AND e do marcador de escala. Suspeitas declaradas antes dessas sondagens. Não executa
IR, SPIR-V ou GPU. Sem instalar dependências, repetir corpus, harness completo, mutantes/sanitizers,
glslang/spirv-val, MSVC/Vulkan/GL, jogo/A-B. `git diff --check` limpo. Deltas 7.9: inventário **7.9.7**.
Retorno apenas S10-B1/B2/B3 e o que os deltas tocarem, sem reabrir o lote inteiro por rotina.

### S10.5 Entrega dos deltas B1/B2/B3 (codador, 2026-11-09; base `d2346cc`)

**Ordem pedida:** B1 **`91e8ebc`**, S11 **`0456721`** (relato S11.1), B2 **`1f9c7fe`**, B3 **`c626385`**.
Um commit de código por item. Evidência por caso/mutação e limites em `history/coder-s11-deltas-validation.md`.
Sem buffer cache, branch `tempo`, regra por jogo ou ampliação das famílias restantes.

- **B1:** a guarda distingue Default da marca interna 0xDEADBEEF durante visitas repetidas. Teste novo passa pelo
  frontend **Maxwell legado** e pelo passe de escala com duas SHFL compartilhando uma leitura ou duas independentes;
  centroid continua preservado fora do shuffle e explicitamente recusado nele. **3/32**, mutação que restaura a guarda
  antiga **1/1** por asserção, controle 0/1. Não é teste de escala num driver.
- **B2:** TEX não escalar capturado lê **xyz de Ra, LOD/offsets de Rb/Rb+1 (R20/R21)**, conforme a disposição de ISA
  descrita no parecer. O teste de valor usa words e atribuições literais independentes de value()/in_a: R19=-99,5,
  R20=3,25, R21=0x5e9; antes sairia LOD=-99,5 e offsets zero, agora **3,25 e (-7,-2,5)**. Mantido o escalar 2+2
  capturado sem offsets, também por valor. O fallback limita-se a essas duas formas 3D LL; outras generalizações são
  recusadas explicitamente, sem alterar os caminhos especializados anteriores. **12/476**, **5/5 mutações** finais,
  controle 0/12. Uma mutação intermediária de dimensão sobreviveu e não conta, detalhada no histórico.
- **B3:** H_AND e a comparação complementar precedem a combinação com o acumulador; ambas as saídas são calculadas
  antes das escritas. Oráculo antigo substituído por **tabela literal independente**, conforme OpHSetP2 do NAK.
  O word do revisor confirma true/true + acumulador false + AND → **(false,false)**. Cobre AND/OR/XOR, polaridade,
  H_AND on/off e alias, no Maxwell legado, nativo 0x234 e imediato 0x434. **6/482.701**, **9/9 mutações** por asserção,
  controles 0/1 (CPP), 0/5 (compare), 0/3 (combine). Anchors das três mutações antigas de compare atualizados e executados.

**Regressão medida:** native_shader.cpp inteiro, caso a caso, **350→355** nomes incluindo os seis hidden de captura:
338→343 passam, os mesmos **6 SIGSEGV** do harness parcial e **6 falhas por fixture ausente** permanecem. Nenhuma troca
de estado em caso antigo, cinco novos passam; não são 355 casos verdes. Sem os hidden: 344→349, com os mesmos seis
SIGSEGV. Puro **3/61** após S11 e no final. Dump novo de **85**: **79 aceitos antes e depois**, referência 68, nenhuma
troca de aceitação por programa; faltam cinco cancelamentos de barreira e um ISBERD. Aceitar não prova imagem.
Executor comum **10/10 em cada grupo**, kills somente por asserção. Uma linha conjunta no validation-log.

**Limites/próximo passo:** revisão somente destes deltas e S11; build MSVC e `tests.exe "[native-shader]"`, Ocarina
na abertura/título/Kokiri Forest com imagem e recusas por motivo, FE/Bananza/Pokopia abrindo. Sem sanitizer novo,
emulador/link completo, GPU/jogo/A-B na nuvem. O anchor preexistente de gather-half-order-swapped ainda tem zero
ocorrências (fora do recorte), portanto o runner S10 completo não foi declarado reproduzido. Largura dos offsets de
gather/D3 não foi alterada nem provada. Nenhuma cura da cena 3D ou de queda foi alegada.

### S10.6 Parecer dos deltas sobre `4b927a0` (revisor, 2026-11-09)

**S10-B1/B2/B3 encerrados**, revisão somente dos bloqueantes e adjacente nos commits
`91e8ebc`, `1f9c7fe`, `c626385`, contra S10.4 e relato S10.5.
B1 distingue explicitamente 0xDEADBEEF da localização; preserva visitas repetidas Default e a recusa
centroid no shuffle. B2 usa coordenadas em Ra e metadados Rb/Rb+1 no não escalar, conserva o controle
escalar 2+2 e restringe o fallback às duas formas 3D LL provadas. Valores literais distintos do teste
protegem R19/R20/R21, sem repetir o cálculo do emissor. B3 forma horizontal e complemento antes do
acumulador e calcula ambas as saídas antes de qualquer escrita, inclusive alias; a tabela independente
cobre também o frontend Maxwell legado e a forma nativa em registradores, tocados pela correção comum.

**[D] Ferramenta:** os três anchors de compare anteriores foram reparados e as famílias do delta foram
executadas segundo o relato. O anchor gather-half-order-swapped continua ausente; o runner completo
não é reproduzível até esse reparo, mas falha fechado e não foi anunciado como rodada verde. Isso não
bloqueia estes deltas nem encerra a dúvida anterior sobre largura de offsets de gather.

**Verificação:** leitura de diffs, consumidores, casos, mutações e histórico, sem repetir execuções.
Os números de S10.5 são relatos conferidos: 350→355 nomes, 338→343 verdes, seis SIGSEGV e seis hidden
sem fixture permanecem excluídos. Nenhuma suspeita nova justificou repetir testes/sanitizers/corpus.
Sem MSVC, GPU/jogo/A-B nesta revisão. Código de produção intacto; gates Windows preservados.

## S11. Pedido: forma compacta do HMMA (planejador, 2026-11-09; classe localizada; liberar depois da confirmação do usuário)

**Evidência:** `ocarina-plan.md` O0.15: compute de 8,2 MB (394 mil instruções numa função) gravado antes da queda do driver; a
expansão inline do HMMA (`lower_to_maxwell.h:813` em diante) é a fonte provável. O Eglantine `78743f3` (`lower_to_maxwell.h:1628-1661`
de lá, e o backend SPIR-V que trata o `TENSOR_MUL_ADD`) tem a forma compacta: uma função por programa, chamada a cada HMMA, mesmos
produtos, somas em f32 e arredondamento a half a cada oito produtos.

**Pedido:** a forma compacta como **padrão para todo programa com HMMA** (regra geral, sem jogo nem chave por título), adaptada ao nosso
arquivo e ao nosso backend; a expansão inline continua onde a compacta não serve (HMMA com guarda de predicado, como na referência)
e fica testada.
- **Teste de valor:** para as formas `.1688` e `.16816`, com C presente e `RZ`, a forma compacta dá **os mesmos bits** que a expansão
  atual e que a referência de CPU já usada pelo teste do HMMA, sobre entradas que distingam linhas, colunas e lanes; mutações
  (trocar A/B, pular o arredondamento a cada oito, errar o índice de lane) derrubam.
- **Tamanho:** medir o SPIR-V de um programa com muitos HMMA antes e depois (o `c2f00`/`dda00` do S7 servem) e escrever no relato.
- Backends: SPIR-V obrigatório; GLSL/GLASM recusam com mensagem explícita se não implementarem (sem fingir suporte).
- **Não fazer:** mudar a semântica do HMMA, ligar por jogo/"DLSS", mexer no buffer cache.
**Parar** com relato S11.1 e linha no `validation-log.md`. **Windows:** Ocarina na abertura e na Kokiri Forest sem queda; tela de título
igual; FE e Bananza abrindo (Bananza usa HMMA também).

### S11.1 Entrega: HMMA compacto como padrão geral (codador, 2026-11-09)

**Commit `0456721`**, após B1 `91e8ebc`, sobre o pedido de `d2346cc`. Adaptação própria da referência Eglantine
`78743f3`, sem portar seleção por jogo/DLSS/EDEN_NX2_TENSOR. Todo HMMA suportado sem guarda usa uma chamada à
**mesma função por programa**; K=8/K=16 são argumento dessa função. A forma com guarda de predicado mantém a expansão
inline. Novo pseudo-op interno/IR e emissão SPIR-V, com declaração de lane ID e shuffle. GLSL/GLASM recusam o compacto
com mensagem explícita; perfis SPIR-V/subgroup incompatíveis também recusam. Nenhuma feature de dispositivo ou buffer
cache foi alterada. Salt nativo incrementado para não restaurar a expansão antiga do cache (chega a 5 após B2/B3).

**Valor:** compacto e expansão dão os mesmos bits em .1688/.16816, C/RZ e alias D=A/B/C; preservados os testes de
matriz densa/identidade e os fragments medidos no hardware. **6 casos/2.246.084 asserções** junto aos controles de
escala. Além do interpretador IR, um teste executa as **instruções SPIR-V realmente emitidas** por Sirit em 32 lanes,
contra o oráculo independente de matriz densa com FMA f32 e half a cada oito produtos. Backend + medida: **4/592.924**;
sem I/O/medida, valor/recusas são 2/2054. Inclui subnormais, infinitos, NaN (convenção CPU de teste 0xfe01),
overflow half e sequência que distingue a ordem das somas; perfis 16/64 ou sem garantia de 32 lanes recusam. **7/7 mutações**: A/B, arredondamento intermediário, ordem das somas, lane, recusa de perfil,
padrão compacto e proibição de compacto sob guarda; controles 0/2 e 0/1, executor comum 10/10 em cada grupo.

**Tamanho medido:** programa sintético com **372 HMMA K=16**, acumulador dependente e inputs por lane, mesmo
SSA/identity removal/DCE e backend completo: **8.325.652 → 57.936 bytes** (**−99,30%**). Antes: uma função main,
sem calls/loop; depois: main + um helper, 372 calls e um loop. A expansão retida coincide palavra a palavra com
`d2346cc` em K=8/16 e C/RZ, normalizado só o predicado. Não é medida de shader capturado completo nem do tempo do driver.
Oito módulos reais (dois de valor e seis de tamanho) passaram em **spirv-val Vulkan 1.2**; os de medida usam
SPIR-V 1.5. Código/receitas em `tools/native-hmma-harness/README.md`; detalhes no histórico da entrega.

**Complemento ao desenho recebido em voo (`hmma-design.md`, 394b98a):** mantido um helper com profundidade
por argumento para os dois formatos, em vez de um por formato; mesma ordem e pontos de arredondamento, com guardas
de perfil estritas. Projeções dos HMMA reais de c2f00 (36) e dda00 (144): **543.744→19.036 B** e
**2.170.368→59.356 B**, respectivamente. Inputs/sinks de teste mantêm todos os HMMA vivos; não incluem os acessos e
controle de fluxo originais. A medição de SPIR-V **integral** desses shaders fica pendente: os raws existem, mas o
zip não traz QMD/cbuf/contexto de memória. Detalhe no histórico; sem inventar esse contexto.

**Compilou na nuvem:** frontend/IR e backend SPIR-V completos com Sirit; GLSL/GLASM dispatcher/emissor de recusa
em análise sintática. **Não compilou/rodou por inteiro:** emulador e renderers Vulkan/OpenGL, consumidor runtime
do salt, MSVC, pipelines num driver, GPU/jogo/A-B. Sem sanitizer novo. O novo opcode é interpretado também no teste
IR, mas o teste do backend não usa esse interpretador como oráculo. Nenhuma redução de arquivo prova custo de GPU
ou cura da queda. Regressão completa e falhas preexistentes em S10.5.

**Achado fora do item:** com perfil SPIR-V 1.3 a fixture com shared encontra Workgroup indevidamente listado como
interface de OpEntryPoint (já na base; `spirv_emit_context.cpp:654`), erro do spirv-val antes de 1.4. Não corrigido
neste item; perfil 1.5 declarado e validado na medição final. Não foi atribuído como causa do crash do jogo.

**Windows:** build e `tests.exe "[native-shader]"`; Ocarina na abertura e em Kokiri Forest sem queda, título igual;
FE e Bananza abrindo (também usa HMMA), mais os gates de S10.5. Exercitar com `EDEN_NATIVE_SKIP_HASH` ausente para não
suprimir os programas que se pretende validar; guardar imagem, `.info` e `logs -Pack`. Para isolar custo de S11,
os braços são `91e8ebc` e `0456721`, mesma configuração/cena, com caches nativos da versão efetiva. O A/B ainda não foi
feito. Parada nesta entrega; só revisão/rodada Windows antes de atribuir causa ou avançar outro item.

### S11.2 Parecer contra `hmma-design.md` sobre `4b927a0` (revisor, 2026-11-09)

**Diff `0456721` aprovado por leitura, sem [B] novo; validação Windows/custo pendente.** Conferido o
mecanismo inteiro contra o desenho recebido durante a execução, além de S11.1 e do histórico:
pseudo-op reservado decodificado com guarda de ambiente nativo, IR opaco tipado, snapshots de A/B/C
antes das escritas de D, coleta de uso de lane/shuffle, função definida antes de main, perfil e backends
incompatíveis recusados e salt invalidando o cache nativo. O HMMA com guarda usa inline; o compacto
sem guarda usa shuffle com a pré-condição de subgrupo. Não se introduz recurso de memória/thread novo.

**Variação local aceita:** um helper com profundidade constante por chamada, em vez de um por formato.
O laço pair < K/2, a seleção dos fragments e o arredondamento em cada quarto par implementam K=8/16
na mesma ordem; DontInline e DontUnroll estão presentes. A diferença não altera os formatos suportados
nem a ABI do host, dono ou sincronização. Não há razão verificada para exigir duas funções; o custo
dinâmico de branch/chamada ainda precisa da medição prevista, sem inferir velocidade pelo tamanho.

O backend conserva as somas sequenciais em f32, com produtos half exatamente representáveis, e faz
arredondamento RTE a half a cada oito produtos, incluindo o ponto intermediário de K=16. A prova
recebida não se limita ao interpretador IR: interpreta as instruções SPIR-V emitidas contra matriz
densa independente, com mutações no emissor, formatos/C/RZ e padrões especiais. A convenção de NaN
do teste não garante payload no driver. Não executei novamente os testes nem os módulos validados.

- **[D] Medição incompleta explicitada:** 372 HMMA sintéticos 8.325.652→57.936 B e as projeções dos
  raws sustentam redução estrutural, não medem o SPIR-V integral de c2f00/dda00 exigido no desenho.
  Esse gate continua pendente de QMD/cbuf/contexto real, sem inventar a captura. Não atribuir cura
  da queda ou custo de GPU ao resultado sintético. Medir compilação/imagem e A/B Bananza nos braços
  91e8ebc/0456721, como no roteiro existente; mudança de padrão ainda não tem aceite medido.
- **[D] SPIR-V 1.3:** Workgroup indevidamente listado no EntryPoint é preexistente no contexto comum,
  não foi corrigido nem mascarado: módulos de medida usam 1.5 declarado. Encaminhar ao planejador
  como pedido próprio; a recusa de perfil do helper não equivale a resolver esse defeito comum.
- **[D] Validação de runtime:** full emulador/MSVC, pipelines, driver, cache efetivo e desempenho ficam
  nos gates S11.1. Os seis SIGSEGV e seis hidden sem fixture continuam fora dos verdes; não exigem
  repetir o harness parcial para aceitar estaticamente o delta.

Nenhum teste novo executado pelo revisor: leitura independente da produção/testes/receitas, relato e
contagens, diff check. Sem suspeita concreta restante para aprofundar; sem produção alterada. O1h e
S6 reconferido permanecem fila separada, sem parecer novo por associação a este lote.

## S12. Pedido: formas novas dos jogos de 2026-11-09 (planejador; classe localizada por família)

**Evidência:** `dump_jogos.zip` e logs de `4e593c8`/`b7453ec` (`game-notes.md` G2; `ocarina-plan.md` O0.16). Recusas novas, com a palavra:
- Kirby Air Riders: `native indexed constant load mode` `[00067b82 00000200 00008a00 000e7000]` (dump `040077201be50000_native_11cc243400_rejected_at_40.bin`);
  `unsupported native opcode` `0x80d` `[0000780d c4321111 03fe0000 000fe200]` (dump `…11cc5fc300_rejected_at_410.bin`).
- Ocarina: `native bindless 2D sample mode` `[225d7361 38000014 041e41ff 00014200]`.
- **Fora (critério 2 do S10.2, pede desenho próprio):** `native barrier cancellation exit path` (`0x942`) e `native geometry ISBERD mode` de
  task/mesh, que continuam aparecendo no Ocarina.
**Como no S10.2:** um commit por família, teste de valor com a palavra real, mutação, `tools/native-lowering-diff` contra Eglantine e Lichii
sobre os dumps, `ir_suite.sh` caso a caso. Os `.bin` não estão no git: o usuário anexa `dump_jogos.zip` à sessão.

### S12.1 Entrega (codador, 2026-11-09; base `e6c8e05`; três famílias)

**Commits:** LDC `.IS` **`7b5c176`**, CSMTEST **`d8af647`**, TEX.B 2D com referência **`2711c32`**. Um por família. Mutações em
`tools/native-shader-harness/s12_mutants.py` (bateria única no fim, uma que desliga a forma e uma que troca/descarta um operando).

**Dump:** `dump_jogos.zip` trouxe só os dois programas do Kirby Air Riders (`11cc243400`, `11cc5fc300`); a palavra do Ocarina
(`225d7361 38000014 041e41ff`) vem do pedido, sem `.bin`. Eglantine `78743f3` e Lichii `nx2` (`0ab7736`, mais novo que o do S10.3) aceitam
os dois programas; aqui **0/2 → 2/2** (`tools/native-lowering-diff`). Sem o corpus de 85 (não anexado nesta sessão): a regressão é só o
caso a caso do `ir_suite.sh`.

| Família | Palavra real | Evidência da semântica (grau) |
| --- | --- | --- |
| LDC `.IS` | `00067b82 00000200 00008a00` | campo 78-79 com a numeração do SM70 (NAK `sm70_encode.rs` OpLdc: 0, .il 1, .is 2, .isl 3) e do campo 44 do LDC Maxwell: **verificado**; semântica do IS = `load_constant.cpp` do Maxwell (buffer = índice + (Ra+off)>>16): lida, não rodada em hardware. `.IL/.ISL` continuam recusados (o frontend Maxwell também lança). |
| CSMTEST | `0000780d 80000000 03f06000` (P0) e `… c4321111 03fe0000` (PT,PT) | PT nos dois destinos: NOP, exato. **Destino vivo = falso é CONCESSÃO DECLARADA, hipótese**: nem o NAK nem a tabela ISA documentam; as duas referências fazem o mesmo; é uma condição para retirar. Seletor 0 / 0x6000, predicado de entrada PT e sem campos de registrador; o resto recusa. |
| TEX.B 2D DC | `225d7361 38000014 041e41ff` | ordem de Rb (handle, [offset], referência) = meta do TEX.B Maxwell e `src1` do NAK (`nak_nir_lower_tex.c`: handle, lod, offset, z_cmpr): **verificado por leitura de duas fontes**; sem LOD nem half. |

**Cuidado com os erros do S10.4/S10.5:** nenhum oráculo foi escrito a partir do lowering. LDC: `bank + (Ra+off)>>16` e `& 0xffff`, com decoys onde o
modo comum leria; TEX: registradores distintos para Ra, handle, offset e referência. Nenhuma generalização além das palavras (mode 1/3 do LDC,
CSM com outro seletor, DC com LOD ou half continuam recusados, com teste).

**Rodado (nuvem):** `ir_suite.sh` caso a caso, base `e6c8e05` × final: **349 → 354** casos, **nenhum caso da base mudou**, os 5 novos passam, os mesmos
**6** não verdes (5 SIGSEGV + ballot 134). Mutações: **6/6** por asserção, controles 0/3, 0/2, 0/2. `tools/msvc-check/run.sh e6c8e05`: 2 arquivos, 0 achados.
**Não rodei:** MSVC/Vulkan/GPU/jogo/A-B, sanitizers; só `lower_to_maxwell.h` e o arquivo de teste mudaram.
**Windows (no próximo lote):** `tests.exe "[native-shader]"`; Kirby Air Riders e Ocarina (recusas por motivo), com atenção a CSMTEST: se o jogo sair cedo
onde as referências assumem falso, a concessão está errada. Fora, como pedido: barreira `0x942` e ISBERD task/mesh.

### S12.2 Parecer sobre `8afad4f` (revisor, 2026-11-09)

**LDC.IS e TEX.B DC aprovados por leitura; CSMTEST ajustar: um [B], abaixo.**
7b5c176 conserva mode=0, transporta mode=2 ao LDC Maxwell e recusa 1/3. Conferidos
Slot(IS), soma antes de separar índice/offset, carry, largura e decoys do teste; numeração
confrontada com OpLdc do NAK já disponível. 2711c32 transporta handle/[offset]/referência
em Rb, conta o word adicional na guarda de faixa e põe DC; os testes distinguem fontes.

- **[B] S12-B1 — duas saídas de CSMTEST podem mudar a própria guarda entre as escritas.**
  O novo caso 0x80d aceita guarda de execução arbitrária e emite um PSETP por saída com
  a mesma guarda. Entrada `0000080d 80000000 03906000`, P0=P1=true: o primeiro PSETP
  executa sob P0 e escreve P0=false; o segundo, também sob P0, não executa, deixando
  P1=true. Mesmo a concessão declarada exige false nas duas saídas da instrução que
  passou sua guarda original. Sonda C++20/GCC/O0 no header real confirma aceite e os
  dois PSETP sob P0; execução estreita das guardas/escritas confirma (false,true).
  Não é execução IR/GPU. Os casos novos só usam guarda PT, portanto não pegam alias
  com a guarda. Para encerrar: preservar a decisão original para as duas saídas ou
  recusar explicitamente as formas sem suporte; cobrir guarda verdadeira/falsa,
  polaridade e alias com ambas as saídas, sem converter guardas falsas em execução.

**[D]** CSMTEST vivo=false continua hipótese/concessão autorizada no pedido, não ISA
provada nem lógica exata; ambos PT não testam o caminho vivo. O relatório de corpus,
caso a caso, mutações e msvc-check de S12.1 foi conferido, sem reexecução redundante.
Sem MSVC, GPU/jogo/A-B, sanitizers ou corpus novos. O aprofundamento acima decorreu
somente da suspeita de sobrescrever uma guarda ainda usada pela sequência.

### S12.3 Pedido: delta do S12-B1 (planejador, 2026-11-09; classe localizada)

**Conferido (verificado por leitura):** `lower_to_maxwell.h:1968-1971` emite um PSETP por saída, todos com o `predicate` da
instrução; se a primeira saída é a própria guarda, o segundo PSETP não executa (S12.2).

**O que fazer:** encerrar o S12-B1 como o parecer S12.2 pede: as duas saídas recebem falso quando a guarda original passou, e
nada é escrito quando ela não passou. A forma é decisão local do codador: ordenar as escritas para que a da guarda venha por
último, ou recusar com motivo próprio as formas em que uma saída é a guarda (os dois dumps do Kirby usam guarda `PT`; diga se
a escolha muda o 2/2 do S12.1). Casos: guarda verdadeira e falsa, as duas polaridades, guarda igual à primeira, à segunda e às
duas saídas; mutação que reverta a correção e derrube o caso de alias.

**Não fazer:** mexer em LDC.IS e TEX.B (aprovados) nem na concessão (CSMTEST vivo = falso continua hipótese declarada).
**Parar** com o relato S12.4 aqui e a linha no `validation-log.md`.

### S12.4 Relato: delta do S12-B1 (codador, 2026-11-09; `de9a4b4`, base `5a1511c`)

- **Forma escolhida: reordenar, não recusar.** O PSETP que escreve o predicado da guarda da instrução sai por último (a guarda vista pelo
  Maxwell é `(predicate >> 16) & 7`, o que também cobre a guarda uniforme levada por P6); saída repetida emite um PSETP só. Com a guarda
  passando, as duas saídas valem falso; com ela falhando, nada é escrito. A forma antiga (guarda no primeiro) continua aceita, agora correta.
  `lower_to_maxwell.h`, bloco `case 0x80d`.
- **Os dumps do Kirby não mudam:** os dois programas usam guarda `PT` (índice 7, nunca igual a uma saída viva) e as saídas dos casos
  antigos saem na mesma ordem; o 2/2 do S12.1 não foi alterado (os casos antigos do CSMTEST passam; não refiz o `native-lowering-diff`, sem dump nesta sessão).
- **Caso novo** (`Native CSMTEST writes both outputs even when one of them is its own guard`, 1 caso): executa as instruções
  Maxwell lowered **com as guardas** (`ExecutePredicatedScalarNative`): guarda P0/P1/P3, polaridade normal e negada, valor da guarda
  verdadeiro e falso, quatro formas (nenhuma saída é a guarda, a primeira, a segunda, as duas). A forma do parecer (guarda = primeira saída, outra saída viva,
  guarda verdadeira) está entre elas. O filtro `Native CSMTEST*`: **3 casos / 2280 asserções**, passam. O caso novo cai quando a correção é desfeita
  (mutação abaixo); não rodei o código sem a correção de outra forma.
- **Mutações** (`s12_mutants.py csmtest`, só por asserção): controle sem mutação 0/3; `csm-not-lowered` 3/3; **`csm-guard-write-not-last`
  (nova, desfaz a ordem) 1/3 — o caso novo**; `csm-second-output-dropped` (agora sobre o laço novo) 2/3. A bateria completa dos outros
  grupos do S12.1 não foi repetida (nenhum toca esse código).
- **Regressão:** `ir_suite.sh` caso a caso, base `5a1511c` × final, o arquivo inteiro: **353 → 354** casos (o novo), **nenhum caso da base
  mudou**, os mesmos **6** não verdes (5 SIGSEGV + ballot 134).
- **msvc-check** (`run.sh 5a1511c`, depois do commit do MSVC-B1): `2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s)`.
- **Não rodei:** MSVC, Vulkan, GPU, jogo, sanitizers. A concessão do CSMTEST (vivo = falso) segue hipótese declarada.

### S12.5 Parecer do delta S12-B1 sobre `602d86f` (revisor, 2026-11-09)

**de9a4b4 aprovado; S12-B1 encerrado, sem [B] novo.** A ordem usa a guarda efetiva
Maxwell, escreve os outros destinos antes dela e elimina o destino repetido. Assim,
nenhuma escrita anterior altera a decisão das subsequentes; com a guarda negada,
escrever false por último também não cria execução adicional. PT não é escrito.
Conferidos a montagem de predicate, o novo laço, os controles anteriores e o executor
que avalia a guarda a cada instrução lowered. O caso novo distingue guarda/saída,
polaridade, valor e alias em ambas as posições, e a mutação restaura o erro original.
As formas PT capturadas preservam a ordem das saídas vivas. A concessão vivo=false
permanece declarada; este parecer não a promove a semântica provada da ISA.

**Verificação:** só leitura de produção, teste, receita de mutação e relato S12.4,
com a linha de de9a4b4 no validation-log conferida. Não repetidos ir_suite, mutações,
msvc-check ou corpus; sem execução própria de IR/GPU, MSVC, jogo, A/B ou sanitizers.
Nenhuma divergência entre relato e diff justificou nova sonda. Gates Windows e as
limitações de S12.1/S12.4 continuam. Nenhuma outra família reaberta.
