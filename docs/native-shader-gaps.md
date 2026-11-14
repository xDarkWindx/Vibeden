# Lacunas da tradução de shaders nativos (Switch 2 → Maxwell)

Lista viva do que o tradutor (`src/shader_recompiler/frontend/ampere/lower_to_maxwell.h`) rejeita em logs reais.
Uma rejeição de compute pula o dispatch inteiro (`kepler_compute.cpp:192,320`): o efeito some sem erro visível na
imagem. Entra aqui cada padrão novo achado no log, com jogo, cena aproximada, palavras da instrução e contagem.
Correção sempre como regra geral da codificação, com caso em `src/tests/video_core/native_shader.cpp`, nunca por jogo.

Organização: quadro; depois o que já foi tratado, por família técnica (consolidado; pedidos, relatos e pareceres desses itens
estão, com os mesmos rótulos, em `history/native-shader-gaps-record.md`); depois os itens vivos com as seções inteiras (S2,
S10, S11, S12). Estados: `handoff-template.md` 2. O que falta rodar no Windows: `handoff-planner.md` 3.

## Quadro

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| S1 | `RED` com ponteiro uniforme e tipo diferente de U32 | `encerrado`; validado no Windows (efeito visual não comparado) | "Atômicos globais"; registro S1.1 a S1.5 |
| S2 | `INC`/`DEC` de `RED`/`ATOM` viram leitura no recompilador Maxwell | `aberto`; prioridade baixa, pedido localizado pronto | S2, S2.1, S2.2 |
| S3 | forma uniforme `0x8a5` | `aprovado` | "Formas uniformes"; registro S3, S3.1, S3.2 |
| S4 | rejeição repetida a cada dispatch | `retirado`; a rejeição já era memoizada | "Rejeição e diagnóstico"; registro S4 |
| S5 | forma uniforme `0x4a4` e fronteira da reserva de registradores | `aprovado` | "Formas uniformes"; registro S5, S5.1, S5.2 |
| S6 | `IADD3` com imediato sem cópia de sombra | `aprovado` | "Formas uniformes"; registro S6, S6.1, S6.2 |
| S7 | os três programas de vídeo do Ocarina | `encerrado`; a causa era o binding de 8 MiB, não o tradutor | "Investigações"; registro S7, S7.1 |
| S8 | medida de paridade com o Eglantine e o Fritchii | `encerrado`; originou S9 e S10 | "Investigações"; registro S8, S8.1 |
| S9 | pacote do Ocarina (PR #87 do Fritchii), famílias 1 a 3 | `aprovado` | "Comparação, conversão e sombra"; registro S9, S9.1, S9.2 |
| S10 | famílias da cena 3D do Ocarina | `aprovado`; S10-D do anchor `gather-half-order-swapped` com o planejador | S10 a S10.6 |
| S11 | HMMA compacto (`hmma-design.md`) | `aprovado`; falta o A/B; a queda do driver no Ocarina não vinha deste compute (`ocarina-plan.md` O0.17.1) | S11, S11.1, S11.2 |
| S13 | handle de textura de tabela em buffer escolhido por `SelectU32`, `Phi` ou `CompositeExtractU32x2` (`texture_pass.cpp`, `MakeInst`: "Unresolved buffer-backed texture expression") | `aprovado`: S13-B1 fechado e S13-D1 atendida em S13.14; delta `3e6c734`, relato S13.12; as três formas do `Tracker` (relato S13.3); nenhum handle da amostra fica sem resolver, mas 129 de 152 programas passam a parar na operação (S13b); 137 pipelines do Ocarina na entrada da cena 3D (`90c3bae`); dump no repositório | S13, S13.1, S13.2, S13.3, S13.8, S13.12; `ocarina-plan.md` O0.20; `docs/dumps/README.md`; `tools/native-texture-handle-probe` |
| S13b | amostragem com profundidade e `ColorArray2D` no caminho de textura em buffer | `aprovado` (parecer S13.18, sem [B]; S13b-D4 fechada em S13.19); falta a rodada do Windows (`handoff-planner.md` 3) e a medida do custo | S13.11, S13.15, S13.16, S13.18, S13.19; S13.21 (exame de rotina: S13b-D5, custo por draw e memória da tabela no Ocarina, e S13b-D6) |
| S13c | o bind da tabela de texturas em buffer: no Ocarina a "tabela" tem 180 mil registros e era ligada inteira a cada draw | `aprovado`; S13c-B5 fechado em S13.38 pela evidência de S13.36; B1 a B4 atendidos em S13.37; pendências de validação em `handoff-planner.md` 3 | S13.28, S13.29, S13.30, S13.31, S13.32, S13.33, S13.34, S13.35, S13.36, S13.37, S13.38 |
| S13d | forma A do handle por pixel/iteração: sombras do Ocarina | `aprovado`; Windows feito (S13.46): a forma A traduz (54 recusas viram 15, todas do `Phi`), sem `limit 1024`; **a sombra não aparece**, e não é pela view nula (S13.49); os suspeitos são B2b, B3 e B4 | S13.46, S13.49, S13.50, S13.49, S13.45, S13.44, S13.43 |
| S13.47 | view de cor num descritor de comparação da tabela em buffer (política `buffer_table_depth_on_color`) e contagem por motivo das views nulas | `encerrado`; aprovado no parecer S13.50 (`88ccf5f`, `b9867e4`; relato S13.48); Windows feito (S13.49): `bind` não muda a imagem, contadores em zero; padrão continua `null` | S13.50, S13.49, S13.48, S13.47, S13.46 |
| S12 | formas novas dos jogos de 2026-11-09 | `aprovado`; concessão do `CSMTEST` declarada; fora dele: barreira `0x942` e ISBERD de task/mesh | S12 a S12.5 |
| S14 | recusas do dump do Ocarina de 2026-11-12 (27 `FSWZADD` `0xeb`, 13 `BREAK`, 8 `AST`, 6 `ISBERD`, 3 `ATOMS.POPC` com offset) | `aberto`; só leitura, nenhum pedido ainda | S14 |
| S15 | famílias nativas do Ocarina e B4 task/mesh | `aprovado`; pareceres anteriores preservados; lote curto e deltas SHR/F2I/voto uniforme/subgrupos aprovados em S15.78; validações e defeitos visuais restantes em `windows-pending.md` | S15.60, S15.62, S15.78 |
| S16 | paridade e reestruturação do lowering, operandos declarados e guardas | `aprovado`; S16-B1/B2 fechados; gates de produto anteriores preservados | S16.60; `windows-pending.md` |
| S16.33 | host e perfil do caso oculto montados das máquinas reais do usuário (`EDEN_NATIVE_HOST_FACTS`); leitor do cache de pipelines (`tools/dumps/pipeline_cache.py`) | `encerrado`; revisão de leitura em S16.47 | S16.33 |
| S16.43 | a sombra que pisca: busca no histórico da referência (10 candidatos que não temos); o primeiro, ordem das escritas de compute no Vulkan, conferido no código | candidato 1 em S16.44; os outros `aberto` (entram se a piscada continuar) | S16.43 |
| S16.44 | ordem das escritas de compute antes dos draws, dispatch indireto e WaitForIdle, política `compute_write_order` | `aprovado`; parecer S16.47; falta Windows (validação, piscada e A/B) | S16.44–S16.47 |
| S15 BRX | alvos da captura como o runtime (`valor/16`) | `aprovado`; caminho padrão sem mudança nos 474 programas relatados; frontend direto não exercitado; S15-D11/D12 com planejador | S15.27, S15.29, S15.31 |

## Famílias já tratadas (consolidado em 2026-11-09)

O que cada item deixou valendo no tradutor, por assunto. Commits entre parênteses; contagens e mutações estão no relato do
registro. Pareceres do lote 1 (S3-B1, S5-B2, S9-B1): `history/reviewer-2026-11.md`.

### Formas uniformes e reserva de registradores (S3, S5, S6)

Tudo no bloco de reescrita uniforme de `lower_to_maxwell.h` e em `PrepareRegisterPressure` (`register_pressure.h`).

- **`0x8a5`** (`UIMAD.WIDE.U32` com imediato) é reescrito para a forma vetorial `0x825` e marca o banco uniforme; guarda uniforme
  nessa forma é recusado com mensagem (`native uniform wide multiply mode`). O par de destino `URd:URd+1` mapeia para
  registradores consecutivos, inclusive `UR62:UR63` (S3.1 `f58d273`; S3.2).
- **`0x4a4`** (UIMAD uniforme com imediato) é reescrito para `0x424`: a forma `0x4` leva o imediato no **somando**; a forma `0x8`
  é a que o tem como multiplicador. A primeira versão mandou para `0x824`, com um teste escrito com a mesma fórmula errada, e
  produziu o artefato roxo do Ocarina; corrigido em `26fa6b2` (S5.1, com a retirada; `ocarina-plan.md`, "Vídeo: metade de cima
  preta"). **Regra que ficou:** teste de forma nova usa valores que distinguem os operandos.
- **Fronteira da reserva** de registradores para uniformes estendidos (`17f8e3f`) e a cobertura da segunda passada (S5.2).
  Adaptação própria: o layout de registradores uniformes daqui é diferente do do Eglantine, então não houve porte em bloco.
- **`0x810`** (`IADD3` com imediato) e `0x210` entram na tabela de operandos de `PrepareRegisterPressure`, com cópia de sombra
  quando o destino cai na reserva (S6.1 `bffb524`; parecer S6.2).
- Não importado do Eglantine, com motivo em S5.1: `0x896 → 0x816` (há caso nativo próprio), as formas com guarda
  (`guarded_lea`, `guarded_add`) e a saída de predicado do `ULOP3`.

### Comparação, conversão e sombra de registradores altos (S9)

- **Família 1:** `ISETP.EX` com acumulação, segundo destino e combinação, sem estragar os predicados de entrada (`9b00ca8`).
- **Família 2:** `F2I` com fonte negada, `-Rs` e `-|Rs|` (`852f0f9`).
- **Família 3:** sombra de registradores altos em `FADD`, `FMUL`, `FFMA` e `ALD` (`7c0f97d`). Um operando de vários
  registradores que cruza a fronteira de um quarteto com algum componente na reserva é **recusado** (`native register shadowing
  mode`), em todas as formas multi-registrador (S9-B1, `b1a32f1`, S9.2).
- Cada família foi medida com `tools/native-lowering-diff` no dump do S8 e provada por valor no IR (S9.1). Aceitar um programa
  não prova a tradução dele.

### Atômicos globais (S1; S2 aberto)

- **`RED` (`0x98e`) com ponteiro uniforme** aceita o tipo F32 além de U32 (o tipo fica nos bits 73 a 76 da instrução; fontes da
  codificação em S1.1). S32 continua recusado no tradutor nativo (S1.4). Implementado em `4eb543a`, B1 corrigido em `29f34a6`,
  validado no Windows (S1.5, segunda).
- **`INC`/`DEC` U32 de `RED`/`ATOM`** ainda viram leitura no recompilador Maxwell, embora o backend SPIR-V tenha os atômicos:
  é o S2, abaixo.

### Rejeição e diagnóstico (S4)

- Uma rejeição de programa nativo já é memoizada (`ThrowIfRejected`); o pedido de memoizar não tinha o que fazer (S4.1,
  `4b3aba0`). Os contadores de rejeição lembrada ficaram, em caminho lento.
- **Retirado:** "as congeladas do Ocarina vêm das rejeições" (S4.2, segunda; `ocarina-plan.md`, "Congeladas na abertura").
- O custo por dispatch rejeitado (`FlushWork` e `FlushCaching` antes da busca) não foi medido e não tem pedido.

### Investigações e ferramentas (S7, S8)

- **S7, programas de vídeo do Ocarina** (`bd700`, `c2f00`, `dda00`): nenhuma divergência achada na tradução; a metade preta
  vinha do binding de 8 MiB (`gpu-contract-inventory.md` 7.9). O "128/128" e a conferência de ponteiros do S7.1 **não valem
  como evidência** (`ocarina-plan.md` O0.13.11): a sonda `tools/native-s7-probe` não confere destino nem cardinalidade e só
  volta a ser usada depois de corrigida.
- **S8, paridade com os forks:** `tools/native-lowering-diff/run.sh <dump> <src de referência>` roda o nosso
  `lower_to_maxwell.h` e o de um fork sobre cada programa recusado e diz quem aceita e por que recusa. É a medida de "aceitos
  antes e depois" de cada família nova; não mede correção.
- Para um programa novo recusado: com `dump_guest_shaders` ligado, o emulador grava o programa inteiro em
  `user/dump/<titleid>_native_<base>_rejected_at_<offset>.bin`; a palavra real do dump vira o caso de teste.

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

### S2.3 e S11-D: dicas de leitura (planejador, 2026-11-09; leitura rápida do código sobre `d94477a`, **hipótese**, nada rodado)

- **S2:** o caminho rápido é o do pedido S2.2 (tirar U32 de `AtomOpNotApplicable` para `INC`/`DEC`, com o teste de volta).
- **S11-D (`Workgroup` na interface com SPIR-V 1.3):** em `spirv_emit_context.cpp`, o `interfaces.push_back(shared_memory_u32)`
  da memória compartilhada não tem a guarda `supported_spirv >= 0x00010400` que o resto do arquivo usa. Rápido: pôr a guarda
  nessa linha. Elegante: um helper único de inclusão na interface que aplica a regra da versão em todo lugar.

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
**Retirado (2026-11-10, `ocarina-plan.md` O0.19.2):** "Vulkan emite `OpInterpolateAtCentroid`, inclusive para FragCoord.w" como
comportamento correto. O Vulkan não tem `FragCoord` centroid, o glslang recusa a forma e o driver da NVIDIA cai ao criar o
pipeline (O5); a leitura centroid de builtin passa a ser carga normal, contada.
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

## S13. Pedido: handle de textura de tabela escolhido por seleção (planejador, 2026-11-10; sobre `7f66f5b`; investigação e porte)

Meta 2 do usuário: o Ocarina jogável (`perf-ledger.md` 5). A cena 3D sai quase branca e ~27% dos draws são recusados por
falta de pipeline (`ocarina-plan.md` O0.20 e O0.21). Quem investiga é o **codador**, porque pede harness (`AGENTS.md` 2).

- **Problema (verificado em `texture_pass.cpp`, `MakeInst`, e em `ir_opt/buffer_texture.h`):** 137 pipelines gráficos
  falham com `Unresolved buffer-backed texture expression` (raiz `SelectU32` 128, `Phi` 8, `CompositeExtractU32x2` 1;
  "after 0 references (0 recovered origins)"). A mensagem sai quando `BufferTexture::Tracker::FindForUse` não resolve o
  handle e a expressão contém um valor carregado de memória (`ContainsLoadedHandle`). O `Tracker` **já trata** `SelectU32`
  e `Phi`, mas só quando os dois lados resolvem pela `Track` para a mesma tabela (mesmo cbuf, offset e passo). O que não
  se sabe é por que os lados não resolvem: a forma não foi lida.
- **Hipóteses a separar (nenhuma verificada):** (a) um lado da seleção não vem de tabela (handle de cbuf ou constante
  contra handle de tabela); (b) os lados vêm de tabelas ou campos diferentes; (c) a carga ficou como `LoadGlobal*` porque
  o passe de storage achou vários candidatos (`global_memory_to_storage_buffer_pass.cpp`, `native_runtime_bounds`) e a
  `Track` só aceita `LoadStorage*`; (d) o descritor está marcado `is_written`, que a `Track` recusa; (e) outra forma do
  endereço (sem `ISub32` do ponteiro alinhado, ou com produto que `Multiply` não reconhece).
- **Passo 1, reproduzir na nuvem.** O dump está em `docs/dumps/2026-11-10-ocarina-cena3d/` (`docs/dumps/README.md`). Rodar
  os programas de fragmento do dump pelo tradutor real até o `TexturePass` (`ir_suite.sh` ou harness próprio, o que for
  menor) e listar os que lançam a mensagem. Para cada **forma distinta** da expressão do handle: o IR da raiz até as
  cargas, quantos programas a têm, e qual das hipóteses é. Se o dump não tiver o que o tradutor precisa (cbufs lidos na
  tradução), diga o que falta: vira pedido de dump ao usuário.
- **Passo 2, forks primeiro (`AGENTS.md` 4).** Ver como `zortos293/lichii` (branch `nx2`), `Eglantine-Community/Eglantine`
  e os outros da lista resolvem a mesma forma (procure o equivalente de `buffer_texture.h` e da mensagem). A sessão
  clona repositórios públicos por `git clone --depth 1`.
- **Passo 3, entrega.** Se um fork resolve e o porte não muda contrato, dono, thread nem o padrão de outro caminho:
  **porte direto** (caminho curto de `AGENTS.md` 2), com origem citada, casos por forma em `native_shader.cpp` e mutações.
  Se não: pare com o relato do passo 1 e uma proposta; o planejador fecha o desenho.
- **Mitigação aceitável, se a forma exata for cara (`AGENTS.md` 4.1):** resolver a seleção para um dos lados, ou ligar a
  união das tabelas, desde que **contado e logado** por programa e com o que fica relaxado dito no relato. Recusar o draw
  é o pior resultado para o jogo; desenhar com a textura errada num caso raro é aceitável se estiver declarado.
- **Não muda:** programas que hoje resolvem (medida: os casos existentes de handle de tabela e o `tests` do FE continuam
  iguais); nada por ID de jogo.
- **Medidas e validação:** harness e mutações do que entrar; `msvc-check`. **Windows:** Ocarina na cena 3D andando:
  contagem de `Unresolved buffer-backed texture expression` e de `rejected (no pipeline ...)` antes e depois; a imagem;
  FE abrindo (ele usa tabelas de handle em buffer). Custo esperado: só na tradução. Mais draws desenhados mudam o
  trabalho da cena: a âncora do Ocarina é medida de novo (`perf-ledger.md` 2).
- **Pare se:** a correção pedir mudar o passe de storage, o `Track` do ponteiro ou a interface com o cache de texturas
  (`compact_texture_table.h`); ou a forma depender de dado que só existe em execução.

### S13.1 Relato: passos 1 e 2, as três formas do handle e o que vem depois (codador, 2026-11-10; sobre `e6058f1`)

Parei no fim do passo 2, como o pedido manda: nenhum fork resolve a forma sem mudar a interface com o cache de texturas.
Nenhum commit de código do tradutor; entrou a sonda de investigação `tools/native-texture-handle-probe` (README, `run.sh`,
27 s) para reproduzir tudo abaixo a partir do dump do repositório.

- **Passo 1, reprodução na nuvem (medido, 1 rodada, determinística).** A sonda traduz os 868 `.ash` de vs e fs do dump pelo
  tradutor real, na sequência de `TranslateProgram`, atrás de um cabeçalho de 0x50 bytes zerado e com todo cbuf lido como 0.
  Resultado: **716 passam; 152 lançam** `Unresolved buffer-backed texture expression` (raiz `SelectU32` 98, `CompositeExtractU32x4`
  53, `Phi` 1). Não bate com a lista do log (`SelectU32` 128, `Phi` 8, `CompositeExtractU32x2` 1): o dump junta as partidas de
  dois dias e o log é de uma; a raiz que cada programa lança é a do primeiro uso. Para ver todas as formas, a sonda reabre
  cada programa que falhou, para antes do `TexturePass` e lista **todo** uso de handle que o `FindForUse` não resolve.
- **As formas (verificado pela sonda; programas = programas com pelo menos um uso da forma, as famílias se sobrepõem):**

  | Família | Programas | Forma | Hipótese do pedido |
  | --- | --- | --- | --- |
  | A | 54 (+1 com `Phi`) | `CompositeExtractU32x4(LoadStorage128(binding, ptr + idx*96 + 96 - alinhado), 0)`: tabela de passo 96, campo no deslocamento **96** | (e), outra forma do endereço: `Track` exige `offset < stride` (`buffer_texture.h`, fim de `Track`), e 96 não é menor que 96 |
  | B | 111 | `SelectU32(VoteAny(true), ShuffleIndex(CompositeExtractU32x2(LoadStorage64(...), 0), FindUMsb32(ballot & -ballot), 31, 0), reserva)`; o endereço é `ptr + (idx << 5) + 16 ou 24`, com `idx = Select(cbuf4[136] & 0xC0000000 != 0x80000000, 0, (cbuf4[136] & 0xFFFFF) + cbuf5[748])` | (a) parcialmente: o lado carregado é tabela e a reserva não é (`UndefU32`, handle de cbuf, constante ou cadeia de `Phi`); e (e): o produto é um `ShiftLeftLogical32`, que `Multiply` não reconhece |
  | B2 | 86 | como B, com o `+16` dobrado dentro de uma seleção entre dois endereços: `relative = Select(c, 16, (idx << 5) + 16)` | (e) |

  Leitura da B (verificado no IR): `VoteAny` de um `true` imediato vale sempre verdadeiro numa lane que executa, então a
  seleção é o lado do `ShuffleIndex`; o `ShuffleIndex` a partir da primeira lane ativa (`FindUMsb32(ballot & -ballot)`) é o
  "readfirstlane" do compilador (o mesmo que o fork chama de R2UR) e o índice só depende de cbuf e constantes, logo é uniforme
  no warp: o `ShuffleIndex` é a identidade **provável** por construção. A reserva nunca roda. As hipóteses (b), (c) e (d) não
  aparecem: com o experimento abaixo todos os loads resolvem pela `Track`, que já exige `LoadStorage*`, `count == 1` e
  descritor sem `is_written`.
- **Experimento de diagnóstico (cópia do cabeçalho no scratch, nada commitado).** Com quatro alterações juntas (`offset >=
  stride` aceito; `Find` atravessa `ShuffleIndex` e `Select(VoteAny(true), x, _)`; `Multiply` aceita `<< k`; a seleção de
  endereço de B2 resolvida por um dos braços, só para contar) **todos** os handles da amostra resolvem, e os 152 programas
  mudam de causa: **129** passam a lançar `Buffer-backed texture operation or type is not implemented` e 23 `array bounds or
  descriptor limits` (esta é artefato da sonda: o cbuf lido é 0 e o tamanho da tabela sai 0). Aplicadas em sequência: só a primeira
  resolve A; B precisa das três seguintes.
- **O que isso muda no escopo (verificado, `texture_pass.cpp`, `MakeInst`):** o caminho em buffer só aceita `SampleImplicitLod`
  e `SampleExplicitLod` de `Color2D` ou `ColorCube`, sem profundidade, mais `QueryDimensions` de largura. Depois que o handle
  resolve, os usos recusados são: `SampleDrefImplicitLod` **com profundidade** (500 usos, 54 programas), `SampleImplicitLod`
  de **`ColorArray2D`** (378 usos, 63 programas) e `SampleExplicitLod` de `ColorArray2D` (150 usos, 25 programas). Ou seja,
  **resolver o handle (S13) sozinho não faz esses draws existirem**: a falha só troca de mensagem. Os logs atuais não mostram
  essa segunda parede porque cada programa lança na primeira. Acrescentar profundidade e array ao caminho em buffer mexe em
  `BufferTextureSource` e no consumidor em `compact_texture_table.h` (a interface com o cache de texturas): fora do que
  este pedido autoriza. Proponho como item à parte (S13b).
- **Passo 2, forks (verificado por leitura nos `nx2` de hoje: `zortos293/lichii` `093e264`, `Eglantine-Community/Eglantine`
  `78743f3`, `Frizti/Lichii` e `Frizti/Fritchii` `f66ea63`).** Nenhum tem `buffer_texture.h`, o `Tracker` nem a mensagem (a busca
  só acerta `renderer_opengl/present/layer.*`). Resolvem o handle vindo de storage por **programas de handle**
  (`texture_pass.cpp`, `BuildHandleProgram`/`BuildHandleNode`, `HandleOp::Storage`, `Info::handle_programs`, campo
  `handle_program` do `ConstBufferAddr`): a expressão inteira do handle vira um bytecode avaliado por draw no lado do cache.
  Ali `ShuffleIndex`, `VoteAny` e `VoteAll` são lidos como identidade ("a value made uniform (R2UR): the same in every lane"),
  `Phi` escolhe a entrada definida ou a embaralhada e `SelectU32` vira `Op::Select`. Isto confirma a leitura de B, mas o
  mecanismo muda a interface com o cache (o handle passa a ser calculado por draw) e é um desenho outro que o nosso
  `BufferTextureSource`: não é porte direto.
- **Proposta para o desenho (grau: hipótese, o experimento só mostra que resolve, não que a imagem sai certa):** três
  mudanças no `Tracker`, que ficam em `buffer_texture.h` e não tocam o passe de storage nem a interface com o cache:
  1. **A, exata:** quando `offset >= stride`, o índice vira `index + offset / stride` e o campo `offset % stride` (um `IAdd32`
     emitido como no ramo do `SelectU32`). Limite a declarar: o índice `+1` pode passar da tabela, e a verificação de
     `size / stride` do `MakeInst` não o vê.
  2. **B, exata quando provada:** atravessar `Select(VoteAny(true), x, _)` para `x` (exato: a lane que executa está ativa) e
     `ShuffleIndex(v, primeira lane ativa)` para `v`, **só se** o endereço de `v` depende apenas de `GetCbufU32`, constantes e
     aritmética (uniforme no warp, prova por varredura da expressão). Sem a prova, recusa como hoje. Mais `ShiftLeftLogical32`
     como produto em `Multiply`.
  3. **B2, exata:** seleção entre dois endereços com o mesmo passo e o mesmo campo vira índice `Select(c, i_a, i_b)` (como o
     ramo de `SelectU32` já faz com dois `Track`); um braço constante é o índice 0 com o campo dobrado.
  Contagem e log por programa quando uma delas age (4.1 pede o relaxado declarado; aqui só 1 tem limite). Testes: um caso por
  forma em `native_shader.cpp` com o IR montado à mão, mutação que derruba cada um, e a sonda como medida de efeito.
- **Pedidos ao planejador:** (1) fechar o desenho das três mudanças, ou mandá-las como localizadas já com este relato; (2)
  decidir se S13b (profundidade e array no caminho em buffer) entra, já que sem ele a imagem não muda para 129 dos 152
  programas; (3) como o dump não traz cbufs, o limite de tabela (`size / stride`) só se valida no Windows.
- **Só o Windows confirma:** nada foi mudado no tradutor; a sonda não prova imagem. Quando as formas entrarem: contagem de
  `Unresolved buffer-backed texture expression` e de `Buffer-backed texture operation or type` por tipo, e a cena.

### S13.2 Fechamento: as três formas entram já; profundidade e array viram S13b (planejador, 2026-11-10; sobre `d4cc6a0`)

Conferência do relato S13.1 (leitura; a sonda e as contagens são do codador, uma rodada determinística, não repetida): a
investigação responde ao pedido e muda o tamanho do problema. **Resolver o handle é necessário e não basta:** 129 dos 152
programas param logo depois, porque o caminho em buffer não aceita amostragem com profundidade nem `ColorArray2D`.
Decisões, pela prioridade de `AGENTS.md` 1 (o que faz o jogo desenhar):

1. **As três mudanças do `Tracker` entram agora, como localizadas, com S13.1 como especificação** (itens 1 a 3 da
   "Proposta para o desenho"). Ficam em `ir_opt/buffer_texture.h`, não tocam o passe de storage nem a interface com o
   cache. Sem rodada de desenho: a forma foi lida em 152 programas reais e a revisão é a do diff.
   - **A (campo no deslocamento maior ou igual ao passo):** exata. O índice `+ offset / stride` só aponta depois do último
     elemento se o próprio programa lê fora da tabela, o que já vale para qualquer índice dinâmico de hoje; dizer isso no
     comentário.
   - **B (`Select(VoteAny(true), ShuffleIndex(...), reserva)`):** só com a prova de uniformidade do endereço (apenas cbuf,
     constantes e aritmética). **Sem a prova, recusa como hoje**, com a contagem dizendo quantos programas ficaram assim.
     `ShiftLeftLogical32` como produto em `Multiply`.
   - **B2 (seleção entre dois endereços do mesmo passo e campo):** exata.
   - **Nada em silêncio:** contagem por forma que agiu e por recusa, junto da linha que já sai por programa recusado; e a
     sonda `tools/native-texture-handle-probe` como medida de efeito (quantos dos 152 mudam de causa).
   - **Testes:** um caso por forma em `native_shader.cpp` com o IR montado à mão, mais os negativos (B sem uniformidade;
     B2 com passos ou campos diferentes; A com deslocamento que não é múltiplo de 4). Mutação por asserção para cada um;
     controle 0. `msvc-check`.
2. **S13b entra, com prioridade alta, e precisa de desenho:** amostragem com profundidade (`SampleDref*`) e
   `ColorArray2D` no caminho de textura em buffer. Mexe em `BufferTextureSource` e em `compact_texture_table.h` (a
   interface com o cache de texturas). **O rascunho é do codador** (`AGENTS.md` 2: a investigação pede leitura de código
   e a sonda), logo depois da entrega do item 1, **sem código**: o que cada uso precisa do cache (tipo da view, sampler
   de comparação, camada do array), o que muda no descritor e na tabela compacta, quais jogos passam pelo caminho (o FE
   usa a tabela compacta; o custo se mede lá), e a comparação honesta com a alternativa dos forks (programas de handle
   avaliados por draw, `Info::handle_programs`): custo de portar, o que resolve a mais, o que custa por draw. Uma rodada
   de revisão antes de codar.
3. **Limite da tabela (`size / stride`)** só se valida no Windows: entra na rodada do Ocarina, com a contagem das duas
   mensagens (`Unresolved buffer-backed texture expression` e `Buffer-backed texture operation or type`) por tipo.

- **Efeito esperado, sem enfeite:** com o item 1 sozinho a imagem do Ocarina quase não muda (23 programas, no máximo,
  passam a existir; os outros 129 só trocam de mensagem). O ganho de imagem vem com o S13b.
- **Pare se (item 1):** uma forma pedir mudar `texture_pass.cpp` além da contagem, o passe de storage ou
  `compact_texture_table.h`; ou a prova de uniformidade da B pedir análise de fluxo além da varredura da expressão.

### S13.3 Relato: as três formas do handle no `Tracker` (codador, 2026-11-10; `86f066f..cc91280`)

Item 1 de S13.2, como localizado. Mudanças em `ir_opt/buffer_texture.h` (o `Tracker` e `Track`) e, em `texture_pass.cpp`, só a contagem (a mensagem
de "Unresolved ..." e uma linha de log por programa). Não toquei o passe de storage, o `BufferTextureSource` nem `compact_texture_table.h`.

- **A, campo no deslocamento maior ou igual ao passo (exata).** `Track` foi dividido em `ParseLoad` (o load e o endereço), `ResolveRelative` e `MakeAddress`. Com `offset >=
  stride` o endereço guarda `index_bias = offset / stride` e `offset % stride`; `Tracker::Find` e `FindForUse` emitem uma vez `IAdd32(index, bias)` na frente do handle, de modo que o
  consumidor continua lendo um índice só (`source->index`). Deslocamento sem alinhamento de palavra, mais de 0xffff registros à frente ou campo que não cabe: recusa como antes. O limite que
  S13.2 mandou dizer no comentário está em `MakeAddress`: o índice `+ n` só aponta depois do último elemento se o próprio programa lê fora da tabela. A identidade de um registro passou a ser
  (`base_index`, `index_bias`): `SameArray`, `SameRecord` (as exclusões) e o `FindForUse` comparam os dois.
- **B, `Select(VoteAny(true), x, _)` e o `ShuffleIndex` da primeira lane (exata com prova).** O primeiro é exato (a lane que executa está ativa; a reserva nunca roda). O segundo só é atravessado
  quando a lane é `FindUMsb32(b & -b)` com `b = SubgroupBallot(true)`, o grampo é 31 e a máscara 0, **e** o endereço do load depende só de constantes, palavras de cbuf e aritmética (varredura
  `UniformExpression`, 1024 nós, sem Phi, load, registrador ou operação de lane). Sem a prova, o handle fica recusado como antes e `refused_non_uniform` conta. `Multiply` aceita `x << k` (2 a 16) como produto.
- **B2, seleção entre dois endereços (exata).** `FindSelectedAddress`: o endereço relativo é `Select(c, p, q)`; cada braço é um produto ou uma constante (índice `constante / passo`, campo `constante % passo`);
  mesmo passo, mesmo campo; o índice vira `Select(c, ip, iq)` (com o `IAdd` do viés de cada braço, se houver). Passos diferentes, campos diferentes, constante desalinhada ou além de 0xffff registros: recusa.
- **Nada em silêncio.** Cada endereço leva `forms` (bits `FormNextRecord`, `FormShiftProduct`, `FormAddressSelect`, `FormUniformWrapper`); o `Tracker` conta por uso e `texture_pass.cpp` escreve
  `[BufferTexture] program accepted|refused: handle uses resolved through next-record N, uniform-wrapper N, shift-product N, address-select N; uniform wrappers refused for lack of a proof N` quando alguma agiu,
  e a mensagem `Unresolved buffer-backed texture expression` traz os mesmos números. Merge de `Select` e de `Phi` junta os bits dos dois lados.
- **Medido (eu, uma rodada).** `ir_suite.sh '[buffer-texture-forms]'`: 10 casos / 421 asserções; com os demais casos de handle de tabela e de textura
  (`Buffer-backed*`, `Buffer texture*`, `Texture Phi*`, `A repeated*`, `Texture handle tracking*`, mais os novos): 15 casos / 859, tudo passou. Oito casos novos (um por forma, por metade do invólucro, um pelo `TexturePass` e dois de mescla) e dois
  existentes parametrizados com o viés (`Texture Phi specialization` e `Heterogeneous buffer texture records`, este com a marca de outro registro).
  `buffer_texture_mutants.py` (novo; compila o `TexturePass` contra a cópia do cabeçalho): **36 de 36 derrubadas por asserção, controle 0 de 10**. Na construção, **quatro sobreviveram e a causa
  foi o teste, não a regra**: `vote-any-of-anything` (o caso do `VoteAny` de predicado usava o predicado puro), `shuffle-wrapper-flag-dropped` e `vote-wrapper-flag-dropped` (o invólucro de fora sempre punha a
  marca; entrou um caso com cada metade sozinha) e `select-constant-misaligned` (o outro braço já recusava por campo diferente; os dois braços passaram a ter o mesmo campo desalinhado). Nenhuma mutação foi afrouxada.
  `msvc-check 86f066f`: 3 verificados, 0 achados.
- **Efeito na amostra (sonda `native-texture-handle-probe`, 1 rodada).** 868 programas do dump, 716 passam como antes; os 152 que lançavam `Unresolved ...` **deixam de lançar** (0 handles sem resolver); 129 passam a parar em
  `Buffer-backed texture operation or type` e 23 em `array bounds or descriptor limits` (esta é artefato do dump sem cbuf, como em S13.1). Formas que agiram: `next-record` 500 usos em 54 programas, `uniform-wrapper` 614 em 111,
  `shift-product` 614 em 111, `address-select` 86 em 86, `uniform wrappers refused` 0. Tudo bate com S13.1: a prova de uniformidade passou em todos os usos da amostra.
- **Casos que SIGSEGV na base e aqui:** `Native call and return preserve values through the actual shader frontend` (conferido na base `86f066f`, mesmo resultado: 7 asserções, 1 falha por SIGSEGV), e, com o mesmo fim em
  `TranslateProgram` (`__cxa_guard_release@plt` sem resolver, o `Settings::values` que o `ir_suite` não liga), `Native reconvergence register names...` e `Native computed jumps...`; os dois últimos não repeti na base.
  São o limite conhecido do `ir_suite` (`handoff-coder.md` 8), não da mudança.
- **Não compilou na nuvem:** nenhum arquivo da lista (`texture_pass.cpp` e `buffer_texture.h` compilam no `ir_suite`). **Só o Windows confirma:** a linha `[BufferTexture] ...` num log real, a contagem das duas
  mensagens no Ocarina (`Unresolved` esperado em zero), o limite da tabela (`size / stride`, o dump não tem cbufs) e, quando S13b entrar, a imagem. Âncora do Ocarina: não muda até S13b, pois os draws de 129 programas ainda não existem.
- **Lacunas locais decididas:** os bits de forma ficam no `BufferTextureAddress` (campo `forms`) e as contas no `Tracker`; o log é `LOG_INFO(Shader, ...)` por programa, só quando alguma forma agiu; o teste de B usa o IR montado
  à mão (a forma do dump está na sonda).

### S13.4 Rascunho de desenho: S13b, profundidade e `ColorArray2D` no caminho de textura em buffer (codador, 2026-11-10; sobre `86f066f`)

Rascunho do codador pedido em S13.2 (item 2), sem código. **Fase:** `em desenho` (rascunho escrito; falta a rodada de revisão e o fechamento do planejador). Graus: *verificado* = lido no código
ou medido pela sonda; *hipótese* = o que o Windows ou um teste ainda não mostrou.

**Problema (verificado).** Depois da S13 (S13.3), os 129 programas do dump que ainda não existem têm o handle resolvido e param em
`MakeInst` (`texture_pass.cpp`): o caminho em buffer só aceita `ImageSampleImplicitLod`/`ImageSampleExplicitLod` de `Color2D` ou `ColorCube` sem
profundidade, mais a largura de `ImageQueryDimensions`. Os usos recusados (sonda, 1 rodada; programas se sobrepõem):

| Uso | Usos | Programas |
| --- | --- | --- |
| `BindlessImageSampleDrefImplicitLod`, `Color2D` com profundidade | 500 | 54 |
| `BindlessImageSampleImplicitLod`, `ColorArray2D` | 378 | 63 |
| `BindlessImageSampleExplicitLod`, `ColorArray2D` | 150 | 25 |

Nenhum outro tipo ou operação aparece na amostra (gather, fetch, gradiente, `ColorArrayCube` ou 1D/3D em tabela: zero usos).

**O que cada uso pede do cache de texturas (verificado por leitura).**
1. **Tipo da view.** `make_sampled` (`pipeline_helper.h`) já pega `image_view.Handle(desc.type)` do descritor, não do uso, e o `ImageView` de uma TIC 2D cria
   as duas views, `Color2D` (uma camada) e `ColorArray2D` (`vk_texture_cache.cpp`, construtor, `case` de `ImageViewType::e2D`). Logo uma tabela de TICs 2D serve a um
   descritor `ColorArray2D` **sem mudar o cache**. Se a TIC for de outro tipo (cubo, 3D), `Handle` devolve nulo e o caminho já existente (`vk_image_view == VK_NULL_HANDLE`)
   põe a view nula tipada, com no máximo 16 avisos.
2. **Profundidade.** `Sampler::HandleFor(image_view, desc.is_depth)` recebe o `is_depth` mas `MakeKey` não o usa: a comparação vem do TSC do registro. A view de uma
   TIC de profundidade é `Handle(Color2D)` do `ImageView` de formato depth. O que muda é o **vazio**: a view nula de recurso (`NullImageViewParams`) é
   `A8B8G8R8` colorida, e amostrá-la com um sampler de comparação é inválido no Vulkan *(hipótese: não conferi a regra no spec nem com a validação)*. O mesmo risco já existe para
   arrays de cbuf com profundidade; na tabela em buffer ele aparece em registros excluídos ou de outro tipo.
3. **Camada.** É coordenada do `ImageSample*` (componente a mais), não do descritor: nada no cache.

**O que muda no tradutor (hipótese de mecanismo, verificado o ponto de partida).**
- `MakeInst`: aceitar `ImageSampleDref{Implicit,Explicit}Lod` com `is_depth` e os tipos `ColorArray2D` (e `Color2D` com profundidade), mantendo a recusa para o
  resto; a consulta de dimensões continua só de largura. A regra é por **conjunto de pares (operação, tipo, profundidade)** declarado numa tabela, não um `if` por jogo.
- `Add(TextureDescriptor)` já separa descritores por `type` e `is_depth` (compara os dois e o `buffer_source` sem as exclusões): uma mesma tabela passa a gerar
  um descritor por (tipo, profundidade) usado. Efeito colateral a medir: cada descritor ocupa `count` entradas no limite de imagens amostradas (`Buffer-backed
  texture aggregate descriptor limits`, no fim de `TexturePass`), e `buffer_handles(desc)` decodifica a tabela **por descritor** (`BufferTextureHandles` é chaveado por `&desc`), então o custo por draw
  sobe em proporção ao número de (tipo, profundidade) distintos por tabela.
- Exclusões: o mecanismo de tag de `Tracker::Exclusions` já separa registros por tipo quando o programa tem o desvio por tag; sem o desvio, o registro de outro tipo vira view nula tipada.

**O que não muda.** O `BufferTextureSource` (`offset`, `stride`, `size`, `width_query`, `exclusions`), a tabela compacta (`compact_texture_table.h`) e a decodificação dos pares (TIC, TSC).
Se o desenho se mantiver assim, **nenhum arquivo do cache muda**: só `texture_pass.cpp` (a tabela de pares aceitos) e, no caso da profundidade, o tratamento do vazio.

**Quais jogos passam pelo caminho.** O FE usa a tabela compacta e tabelas em buffer (arrays de cbuf com 16 ou mais elementos e as de luz): ele é o jogo onde o custo se mede, e **não ganha descritor
novo** enquanto não usar profundidade nem array em tabela em buffer *(hipótese: conferir nos programas do FE com a sonda e um dump)*. O Ocarina é onde o ganho está: 129 programas de 868.

**Alternativa dos forks: programas de handle avaliados por draw (S13.1).** `Info::handle_programs` (`shader_info.h`), `EvaluateHandleProgram` e `video_core/shader_handle_program.h` calculam
**um handle por uso e por draw**, lendo cbuf e storage na CPU, sem tabela, sem exclusões e sem a restrição de operação: resolvem qualquer expressão que o bytecode cubra, inclusive as
três formas da S13, e a profundidade e o array vêm de graça (o handle é um par TIC/TSC comum). O que custa: (a) porte do gerador (`BuildHandleProgram` e `BuildHandleNode`, no `texture_pass.cpp` do fork) e do interpretador (`EvaluateHandleProgram`), com a interface com o cache
mudada (`handle_program` em cada descritor e em `Info`), fora do que um pedido localizado autoriza; (b) **um interpretador e uma leitura de storage por uso por draw**, em vez de uma decodificação por tabela que fica
em cache enquanto os bytes não mudam, o que pesa onde a cena tem milhares de draws por quadro (Ocarina andando: ~2,8 mil por quadro, `ocarina-plan.md` O0.21); (c) *(hipótese)* perde a verificação de que a tabela inteira
está mapeada, que hoje o draw faz (`Buffer-backed texture array changed or is unmapped`). O que ganha a mais: expressões que a nossa varredura não reconhece (hoje, nenhuma na amostra). **Leitura:** a
nossa via resolve todos os 129 programas da amostra com a mudança de `MakeInst` e sem custo novo por draw; a dos forks é mais geral e mais cara. Recomendo a nossa, e guardar a dos forks como destino
se uma forma de handle aparecer que a varredura não cubra (hipótese: o dump de 868 programas é uma cena).

**Testes e medidas propostos.** (1) Um caso por par aceito em `native_shader.cpp` (operação, tipo, profundidade) pelo `TexturePass`, mais os pares que continuam recusados
(gather, fetch, gradiente, 3D, `ColorArrayCube`, `QueryDimensions` além da largura); mutação por asserção para cada um, controle 0. (2) A sonda
`native-texture-handle-probe`: de 129 recusas por operação para o número que sobra, com a mensagem de quem sobra. (3) Windows: Ocarina andando (contagem das duas mensagens,
`rejected (no pipeline ...)`, a imagem, `Buffer-backed texture entry ... sampling a null view` por quadro) e a **âncora do Ocarina medida de novo**, porque mais draws existem (`perf-ledger.md` 2);
FE só para ver que abre e que o número de descritores amostrados não muda.

**Perguntas para a revisão.**
1. O vazio de profundidade (item 2): view nula colorida com sampler de comparação é aceitável para o primeiro corte, ou o desenho já pede uma view nula de profundidade?
2. Um descritor por (tipo, profundidade): o limite agregado de imagens amostradas basta para as tabelas do Ocarina (contagens por tabela estão nos logs de Windows, não no dump)?
3. Fica a via dos forks só como destino registrado, ou o planejador quer a estimativa de porte e de custo por draw feita agora?

### S13.5 Conferência do planejador sobre S13.3 e S13.4, e o que vai ao revisor (2026-11-10; sobre `7ecb29d`)

Leitura do relato, do rascunho e do `git diff --stat` de `86f066f..cc91280`; nenhum teste repetido (as contagens do relato
e da linha do `validation-log.md` batem; sem suspeita que peça teste profundo).

- **S13 (as três formas):** entrega fiel a S13.2. As quatro mutações que sobreviveram na construção foram resolvidas
  reforçando o teste, não afrouxando a mutação. A sonda confirma o previsto: zero handles sem resolver, 129 programas
  agora parando em operação ou tipo. **Vai à revisão do diff.**
- **Forma dos commits (a não repetir):** os quatro commits de código entraram no `dev` com "work in progress" no título,
  e os três últimos são acertos de teste do primeiro. O histórico compartilhado não se reescreve; fica registrado que
  `AGENTS.md` 2 pede commits compiláveis de um efeito só, com título que diga o efeito.
- **S13b (rascunho S13.4):** o achado que muda o custo é que **nenhum arquivo do cache de texturas precisa mudar**: a
  view `ColorArray2D` já é criada para toda TIC 2D e a comparação de profundidade vem do sampler do registro. O trabalho
  fica em `texture_pass.cpp` (a lista de pares operação, tipo e profundidade aceitos). Respostas do planejador às três
  perguntas, para o revisor conferir:
  1. **Vazio de profundidade:** não aceitar a view nula colorida com sampler de comparação. Amostrar com comparação uma
     view cujo formato não tem o recurso de comparação de profundidade é uso inválido no Vulkan (grau: lembrança da
     especificação, a conferir pelo revisor), e a queda do driver do O5 veio justamente de uma forma inválida que o
     `spirv-val` aceitava. O primeiro corte já usa uma view nula de formato de profundidade para descritor com
     `is_depth`. Isso toca o cache num ponto pequeno; se o revisor mostrar que não é inválido, sai do escopo.
  2. **Limite agregado de imagens amostradas:** só o Windows diz. Entra na rodada como contagem obrigatória; se
     estourar, a recusa já é contada (`Buffer-backed texture aggregate descriptor limits`).
  3. **Via dos forks (programas de handle por draw):** fica como destino registrado, sem estimativa agora. A nossa via
     resolve os 129 programas da amostra sem custo novo por draw; a deles custa um interpretador por uso por draw numa
     cena que já está no limite da thread de trás.
- **Classe do S13b:** localizada, com desenho (muda a geração de código de vários programas; `AGENTS.md` 2). Depois do
  parecer, o planejador fecha e sai o prompt.


### S13.6 Parecer do diff sobre `23c0c41` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: S13-B1. Faixa revisada: `86f066f..cc91280`, contra S13.2.

- **[B] S13-B1:** a materialização do viés pode intercalar instruções comuns entre os `Phi` do bloco.
  Evidência por leitura: `buffer_texture.h`, `Tracker::Find` chama `Materialize(inst, ...)`; para um handle
  `Phi` com `index_bias != 0`, `Materialize` insere `IAdd32` imediatamente **antes desse Phi**. Exemplo:
  dois loads com campo 48 e stride 32 chegam a um Phi de handles, ainda usado numa comparação além da textura.
  Com índices diferentes, `FindRaw` acrescenta um Phi de índices no começo e o resultado fica
  `Phi(indices), IAdd32(index, 1), Phi(handles), comparação`. Com o mesmo índice, fica
  `IAdd32(index, 1), Phi(handles), comparação`. A comparação mantém o Phi de handles vivo após DCE.
  `verification_pass.cpp`, `ValidatePhiNodes`, rejeita ambos; `emit_spirv.cpp`, `PatchPhiNodes`, só recolhe os
  Phi iniciais e portanto também perde os Phi posteriores à soma. Não é só uma exigência de forma: pode produzir
  SPIR-V inválido e acesso além do vetor de Phi no patch. O caso existente “A Phi of two handles keeps the forms
  of every input” usa campo 16/stride 32, sem viés, e não cobre esta combinação.
  **Fecha quando:** todo índice materializado domina os usos sem interromper a sequência inicial de Phi;
  teste com viés não zero e Phi original ainda vivo verifica o IR depois do passe/DCE, com índices iguais e
  diferentes e outro Phi vivo no bloco. A mutação da posição da soma deve derrubar a asserção.
- **[D] S13-D1:** `ReportBufferTextureForms(..., "program accepted")` ocorre antes dos limites agregados e
  das substituições finais em `TexturePass`; um programa pode imprimir aceito e depois lançar. Alternativa:
  dizer “handles resolved” nesse ponto, ou emitir o sucesso ao terminar o passe. A recusa continua visível.
- **Fora do diff:** nada além do caminho consumidor consultado para provar S13-B1; o defeito é introduzido
  pela materialização nova, não uma reabertura das regras anteriores de rastreamento.

A varredura uniforme é conservadora e limitada; as formas A/B/B2 e a separação de S13b seguem o fechamento.
Contagens do relato e do registro conferidas: 10/421, vizinhos 15/859, 36 mutações com controle 0/10,
sonda 152 → 0 recusas de handle. Esses resultados não exercitam a ordem de Phi com viés acima.

**Rodou:** só leitura do diff, testes, mutações, consumidores e registro; `git diff --check` nos documentos.
**Não rodou:** nenhum harness, mutação ou compilação; não repetidas as rodadas da faixa citada. S13-B1 é
prova estática, sem reprodução executada nem ocorrência atribuída ao dump. Windows/jogo continuam pendentes.

### S13.7 Parecer do desenho sobre `23c0c41` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: S13b-B1. Revisados S13.4 e respostas S13.5.

**Resposta 1 conferida:** a regra lembrada está correta **para uma view real sem o recurso necessário**.
[Vulkan, VUID-vkCmdDraw-None-06479](https://docs.vulkan.org/spec/latest/chapters/drawing.html#VUID-vkCmdDraw-None-06479)
exige `VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT` ao amostrar com comparação; antes de
Vulkan 1.3/`VK_KHR_format_feature_flags2`, a regra 06478 exige aspecto de profundidade.
A especificação de formatos garante o recurso para formatos de profundidade amostráveis; não se deve
transformar isso numa afirmação de que todo formato colorido é proibido em toda implementação moderna.
O código atual não consulta esse recurso para o substituto `A8B8G8R8_UNORM`.

Há duas rotas: `ImageView(NullImageViewParams)` retorna sem criar imagem quando `HasNullDescriptor()`;
nesse caso o handle é `VK_NULL_HANDLE`, não uma view colorida. Sem o recurso, cria uma imagem colorida real.
Manter a proposta de substituto de profundidade nessa segunda rota é uma solução portável coerente;
não há motivo para impor a alocação desse substituto à primeira rota. `Sampler::MakeKey` não usa
`is_depth`, e `compareEnable` vem do TSC (`vk_texture_cache.cpp`, construtor de `Sampler`), como o rascunho diz.

- **[B] S13b-B1:** o desenho depende de um fallback “tipado” que não preserva a dimensão/array da operação
  quando não há `nullDescriptor`; corrigir apenas o formato de profundidade deixa a amostragem array inválida.
  Evidência: `pipeline_helper.h`, `make_sampled`, usa `NULL_IMAGE_VIEW_ID.Handle(desc.type)` para o vazio.
  No construtor nulo em `vk_texture_cache.cpp:2694`, o laço preenche **todas** as posições de `image_views`
  com `MakeView(format, COLOR_BIT)` sem passar o tipo; `MakeView` usa `ImageViewBase::type`, inicializado
  como `e1D`, e não o índice do laço. Portanto `Handle(ColorArray2D)` não devolve uma view 2D array.
  As regras de compatibilidade entre a variável de imagem SPIR-V e a view em
  [Vulkan, operações de textura](https://docs.vulkan.org/spec/latest/chapters/textures.html#textures)
  exigem dimensão e array compatíveis; o slot do vetor não torna a view tipada.
  **Fecha quando:** o desenho inclui fallback compatível com dimensão/array **e** profundidade para os
  pares novos, distingue `nullDescriptor` de imagem substituta e inclui validação do descritor/view real
  nessa rota (inclusive `ColorArray2D` sem profundidade), com teste que detecte a seleção errada. Não basta
  testar só a aceitação no `TexturePass` ou validar apenas o SPIR-V sem os recursos ligados.
- **[D] S13b-D1:** retirar a conclusão “sem custo novo por draw” em S13.4/S13.5. O próprio rascunho mostra
  um descritor e uma resolução por par (tipo, profundidade), além do crescimento dos draws aceitos.
  Alternativa: manter a via atual como escolha localizada para destravar o Ocarina, com custo ainda não
  medido, conferir a hipótese de descritores do FE e medir Ocarina andando com draws/quadro e nova âncora.
  Não há medida que justifique bloquear por orçamento; tampouco há comparação medida com o interpretador.
- **[D] S13b-D2:** ampliar a matriz de fallback para registros mistos e sampler. `make_sampled` só filtra
  inteiros ou ausência de view; uma view colorida real da dimensão certa pode sobreviver para `is_depth`.
  Além disso, `HandleFor` recebe a view original mesmo depois de trocá-la pelo substituto. Alternativa:
  conferir o par efetivamente ligado (formato/recurso, aspecto, dimensão, comparação e filtragem),
  incluindo registro excluído/vazio e TSC com comparação desligada. A especificação de texturas também
  define resultado indefinido para Dref com `compareEnable == false`; trocar só o formato não demonstra
  correção da amostragem. Testar a seleção real do fallback complementa os testes de tradutor propostos.
- **Fora do diff:** S13b-B1 é preexistente no construtor da view nula, descoberto ao seguir o fallback do
  desenho; bloqueia este desenho porque a nova aceitação de `ColorArray2D` depende dele e o expõe no caminho
  em buffer. Não bloqueia por si só o diff S13. Outros consumidores do mesmo fallback devem ser registrados
  pelo planejador; não foi feita auditoria geral deles.

A extensão usa o tradutor e a ligação de recursos existentes, sem critério por jogo nem mecanismo paralelo,
e serve à prioridade de recuperar imagem do Ocarina. Manter a alternativa dos forks como destino é razoável.
A contagem dos limites agregados no Windows é necessária; o dump sem cbufs não prova que todos os 129 programas
produzirão pipeline. O planejador fecha as deixas; só S13b-B1 exige delta de revisão.

**Rodou:** só leitura do desenho, cache, ligação de descritores e fontes públicas Vulkan (`textures.adoc`,
`formats.adoc`, `commonvalidity/draw_dispatch_common.adoc` do KhronosGroup/Vulkan-Docs, consultadas nesta data).
**Não rodou:** nenhum teste, build, validação Vulkan ou jogo; desenho sem implementação e sem medida nova.

### S13.8 Pedido: delta de S13-B1, a soma do viés não pode ficar entre os `Phi` (planejador, 2026-11-10; sobre `0809953`; classe localizada)

S13-B1 aceito sem contestação (conferido por leitura do parecer; o defeito é da entrega S13.3).

- **Problema (verificado pelo revisor em `buffer_texture.h`, `Tracker::Find` e `Materialize`; `verification_pass.cpp`,
  `ValidatePhiNodes`; `emit_spirv.cpp`, `PatchPhiNodes`):** para um handle que é `Phi` com `index_bias != 0`, a soma
  `IAdd32(index, bias)` é inserida logo antes desse `Phi`, no meio da sequência inicial de `Phi` do bloco. Isso dá IR
  inválido e pode dar SPIR-V inválido e acesso além do vetor no patch dos `Phi`.
- **Pedido:** todo índice materializado é inserido **depois do último `Phi` inicial do bloco** do handle (ou no ponto de
  uso, se for mais simples e dominar os usos), nunca entre `Phi`. Vale para os três lugares que materializam (`Find`,
  `FindForUse`, e o ramo de seleção de B2).
- **S13-D1 incorporada:** a linha `[BufferTexture] program accepted` passa a dizer `handles resolved`, porque o
  programa ainda pode lançar depois (limites agregados).
- **Testes:** `Phi` de dois handles com viés não zero e o `Phi` original ainda vivo (usado numa comparação), com índices
  iguais e com índices diferentes, e outro `Phi` vivo no mesmo bloco; a asserção confere o IR **depois** do passe e do
  DCE: nenhuma instrução comum antes do último `Phi` do bloco. Mutação: a soma de volta antes do `Phi`; cai por asserção,
  controle 0.
- **Verificação:** `ir_suite.sh '[buffer-texture-forms]'` e os casos vizinhos do relato S13.3, `buffer_texture_mutants.py`
  completo, a sonda (os mesmos 152 → 0), `msvc-check`. Um commit de código, com título que diga o efeito.
- **Pare se:** a correção pedir mudar a posição do `Phi` de índices que o `FindRaw` já cria.

### S13.9 Delta do desenho do S13b: resposta a S13b-B1 (planejador, 2026-11-10; sobre `0809953`; volta ao revisor como delta)

S13b-B1 é aceito como defeito: sem `nullDescriptor`, o substituto da view nula não tem a dimensão nem o array do
descritor (verificado pelo revisor no construtor nulo de `vk_texture_cache.cpp`). **A forma de fechar que proponho é
outra que a do parecer**, por isso volta como delta: em vez de consertar o substituto para todo dispositivo, **as
formas novas só são aceitas onde o `nullDescriptor` existe**.

- **Motivo (`AGENTS.md` 1 e 4.1):** com `nullDescriptor` o vazio é `VK_NULL_HANDLE`, válido para qualquer tipo e formato,
  e nenhum substituto é criado (rota 1 do parecer). É o caso da máquina do usuário (hipótese até o log confirmar; a
  NVIDIA expõe `VK_EXT_robustness2`). Sem ele, o programa continua recusado **como hoje**, contado: nenhum dispositivo
  piora. Consertar a view substituta (dimensão, array e profundidade) é trabalho no cache que hoje não destrava jogo
  nenhum; fica como item aberto de baixa prioridade.
- **Mecanismo:**
  1. `HostTranslateInfo` ganha `support_null_descriptor`, preenchido de `Device::HasNullDescriptor()` onde o
     `host_info` é montado (`vk_pipeline_cache.cpp`); o OpenGL fica em falso.
  2. `MakeInst` (`texture_pass.cpp`) aceita, **só com essa capacidade**, os pares novos por uma tabela declarada de
     (operação, tipo, profundidade): `SampleImplicitLod` e `SampleExplicitLod` de `ColorArray2D`; `SampleDrefImplicitLod`
     e `SampleDrefExplicitLod` de `Color2D` com profundidade. Sem a capacidade, lança uma mensagem própria e contada
     ("needs the null descriptor"). O resto continua recusado.
  3. **Seleção da view no bind, como função pura** (cabeçalho novo em `video_core/texture_cache/`, usado por
     `make_sampled` em `pipeline_helper.h`): dados o tipo e a profundidade do descritor e o que a view do registro é
     (tem handle daquele tipo, formato inteiro, formato com aspecto de profundidade), devolve "usa a view" ou "nulo".
     Regra nova: descritor com profundidade e view **sem** aspecto de profundidade → nulo (hoje uma view colorida da
     dimensão certa sobreviveria; S13b-D2). O nulo continua contado pelo aviso que já existe.
  4. Linha de log na criação do cache de pipelines com o valor da capacidade (`AGENTS.md` 5.6).
- **Declarado, sem tratamento (S13b-D2, segunda metade):** `Dref` com um TSC de comparação desligada dá resultado
  indefinido pela especificação, não uso inválido; o TSC é do jogo e a amostragem sai como sair. Grau: leitura do revisor.
- **S13b-D1 incorporada:** retirada a frase "sem custo novo por draw" de S13.4 e S13.5. Há um descritor e uma
  decodificação da tabela por par (tipo, profundidade), e mais draws existindo. O custo é medido no Ocarina andando, com
  a âncora refeita (`perf-ledger.md` 2), e no FE confere-se que o número de descritores amostrados não muda.
- **Testes:** `TexturePass` pelos pares aceitos e recusados, com a capacidade ligada e desligada; a função pura de
  seleção com a matriz (tipo do descritor × o que a view é × profundidade), incluindo registro vazio, cubo num descritor
  de array, e cor num descritor de profundidade; mutações por asserção: capacidade ignorada; cor aceita para
  profundidade; handle de outro tipo aceito. A sonda: de 129 recusas por operação para o que sobrar.
- **Não muda:** a view nula e seu substituto; `BufferTextureSource`; a tabela compacta; `Sampler::HandleFor`.
- **Pare se:** a seleção não couber numa função pura sem redeclarar o que `make_sampled` decide; ou a capacidade não
  estiver disponível onde o `host_info` é montado.


### S13.10 Parecer do delta de S13b-B1 sobre `b1321b4` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum no desenho S13b. **S13b-B1 fechado no desenho.**
Escopo: S13.9 e os caminhos que a restrição por capacidade e a seleção nova tocam; S13-B1 continua aberto,
sem revisão do pedido S13.8 nesta rodada.

A alternativa atende ao motivo do bloqueio: as formas novas não chegam ao substituto de dimensão errada.
`Device::HasNullDescriptor()` lê `features.robustness2.nullDescriptor`; `vk_pipeline_cache.cpp` monta
`HostTranslateInfo` com acesso ao mesmo `Device`. No construtor `ImageView(NullImageViewParams)`, essa
capacidade faz retornar sem criar imagem, e `make_sampled` conserva `VK_NULL_HANDLE` quando o fallback
não oferece uma view real. Sem a capacidade, a recusa proposta em `MakeInst` mantém o comportamento anterior
para esses pares. Não é necessário consertar o substituto em todos os dispositivos para liberar este desenho.
O critério anterior de testar uma view substituta real deixa de se aplicar aos pares novos: a rota foi excluída,
não declarada correta. O defeito preexistente permanece para planejamento conforme S13.9.

A tabela agora é mais estreita que o rascunho: amostragem comum de `ColorArray2D` e Dref de `Color2D`;
Dref de array não está autorizado por este delta. A capacidade nova soma-se aos limites e às restrições já
existentes do renderer/estágio, sem substituir `support_buffer_texture_handles`. A decisão segue a capacidade
do dispositivo, não a marca da GPU nem o jogo. O log real ainda precisa confirmar a hipótese sobre a máquina
do usuário; a presença do nome da extensão, sozinha, não comprova o recurso efetivamente habilitado.

- **[D] S13b-D3:** na extração da seleção pura, distinguir o formato da imagem do aspecto da **view efetiva**.
  Evidência: `vk_texture_cache.cpp`, `ImageViewAspectMask`, escolhe profundidade ou stencil por formato e
  swizzle para `D24_UNORM_S8_UINT`, `D32_FLOAT_S8_UINT` e `S8_UINT_D24_UNORM`; o construtor passa essa máscara
  ao `VkImageViewCreateInfo`. Logo, classificar só o formato como depth/stencil não implementa a regra escrita
  “view sem aspecto de profundidade → nulo”. Alternativa: aproveitar a informação da criação da view e incluir
  na matriz uma view só de stencil de formato combinado. Conferir também, na entrega, os argumentos reais de
  `make_sampled` e o valor ligado no descritor, para a função pura não ficar correta e desconectada do bind.
- **Fora do diff:** nenhum achado independente novo; o substituto preexistente de S13b-B1 permanece fora da rota
  admitida pelo delta. Esta aprovação não valida os seus consumidores antigos.

As decisões sobre S13b-D1/D2 estão registradas em S13.9: custo ainda por medir, filtro de cor para profundidade
incorporado, TSC com comparação desligada mantido como resultado indefinido declarado. Não há nova medida nem
promessa de recuperar todos os 129 pipelines. A função pura reaproveita a decisão de binding existente; o fechamento
pode preservar o escopo localizado e a restrição aos pares novos. A deixa D3 é decisão do planejador, sem nova rodada
de desenho; a revisão do diff conferirá a implementação e os testes com capacidade ligada/desligada.

**Rodou:** só leitura do delta, `HostTranslateInfo`, montagem Vulkan, capacidade do dispositivo, `MakeInst`,
construtores das views e `make_sampled`; `git diff --check` nos documentos.
**Não rodou:** nenhum harness, mutação, build, validação Vulkan ou jogo: desenho sem implementação, sem motivo
para repetir as rodadas anteriores. A aprovação é do desenho, não do código S13 nem de resultados no Windows.

### S13.11 Desenho fechado do S13b: profundidade e `ColorArray2D` no caminho de textura em buffer (planejador, 2026-11-10; sobre `dbb1d46`)

Substitui o rascunho S13.4, as respostas S13.5 e o delta S13.9; responde aos pareceres S13.7 e S13.10 (sem [B] aberto).
**O codador lê só esta seção.** Classe localizada, com desenho. **Entra depois do delta de S13-B1 (S13.8) no `dev`**:
mexe nos mesmos arquivos.

- **Problema (verificado em `texture_pass.cpp`, `MakeInst`; medido pela sonda em S13.3):** com o handle resolvido, 129
  dos 152 programas do Ocarina param em `Buffer-backed texture operation or type`: o caminho em buffer só aceita
  `SampleImplicitLod` e `SampleExplicitLod` de `Color2D` ou `ColorCube` sem profundidade. Os usos recusados são
  `SampleDrefImplicitLod` de `Color2D` com profundidade (500 usos, 54 programas) e `SampleImplicitLod` e
  `SampleExplicitLod` de `ColorArray2D` (528 usos, 63 e 25 programas).
- **Mecanismo:**
  1. `HostTranslateInfo` ganha `support_null_descriptor`, preenchido de `Device::HasNullDescriptor()` onde o
     `host_info` é montado em `vk_pipeline_cache.cpp`. OpenGL fica em falso. Soma-se a `support_buffer_texture_handles`
     e às restrições de estágio, não as substitui.
  2. `MakeInst` passa a decidir por uma **tabela declarada** de (operação, tipo, profundidade). Entram, **só com
     `support_null_descriptor`**: `SampleImplicitLod` e `SampleExplicitLod` de `ColorArray2D` sem profundidade;
     `SampleDrefImplicitLod` e `SampleDrefExplicitLod` de `Color2D` com profundidade. Sem a capacidade, esses pares
     lançam uma mensagem própria ("needs the null descriptor"), contada como as outras recusas. `Dref` de array e todo
     o resto continuam recusados como hoje.
  3. **Seleção da view no bind como função pura**, num cabeçalho novo em `video_core/texture_cache/`, chamada por
     `make_sampled` (`pipeline_helper.h`) com os valores reais do registro. Entradas: tipo e profundidade do descritor;
     se a view tem handle daquele tipo; se o formato é inteiro; e o **aspecto da view efetiva** (o que
     `ImageViewAspectMask` escolheu ao criá-la: profundidade, stencil ou cor), não o formato da imagem. Saída: usa a
     view, ou nulo. Regras: as de hoje (inteiro ou sem handle do tipo → nulo) mais **descritor com profundidade e view
     cujo aspecto não é profundidade → nulo** (inclui a view só de stencil de um formato combinado). O nulo continua
     contado pelo aviso que já existe ("sampling a null view").
  4. Linha de log na criação do cache de pipelines com o valor de `support_null_descriptor` (`AGENTS.md` 5.6).
  5. A linha `[BufferTexture]` por programa (S13.3) não muda; a sonda ganha a contagem das recusas por par.
- **Dono, thread e lifetime:** não muda. Um campo a mais em `HostTranslateInfo`, por valor.
- **Não muda:** a view nula e o seu substituto (defeito preexistente, fora da rota: item aberto em
  `handoff-planner.md` 6); `BufferTextureSource`; `compact_texture_table.h`; `Sampler::HandleFor`; os pares aceitos hoje.
- **Declarado, sem tratamento:** `Dref` com um TSC de comparação desligada dá resultado indefinido pela especificação
  (não uso inválido); o TSC é do jogo.
- **Custo (não medido):** um descritor e uma decodificação da tabela por par (tipo, profundidade) usado, e mais draws
  existindo. Mede-se no Ocarina andando, com a âncora refeita (`perf-ledger.md` 2).
- **Testes:**
  - `TexturePass` em `native_shader.cpp`: cada par aceito, com a capacidade ligada (passa e gera um descritor por
    par) e desligada (lança a mensagem própria); os pares que continuam recusados (`Dref` de array, gather, fetch,
    gradiente, 3D, `ColorArrayCube`, dimensões além da largura);
  - a função pura, matriz completa: descritor `Color2D`, `ColorArray2D`, `ColorCube`, com e sem profundidade × view
    com e sem handle do tipo × formato inteiro × aspecto cor, profundidade, stencil; registro vazio; cubo num
    descritor de array; cor num descritor de profundidade; view só de stencil de formato combinado (S13b-D3);
  - mutações, por asserção, controle 0: capacidade ignorada em `MakeInst`; `Dref` de array aceito; cor aceita para
    profundidade; stencil aceito para profundidade; handle de outro tipo aceito;
  - a sonda `native-texture-handle-probe` com a capacidade ligada: de 129 recusas por operação para o que sobrar, com
    a mensagem de quem sobra.
- **Medidas e validação:** `ir_suite.sh` nos casos novos e vizinhos, o harness que compilar a função pura (o existente
  mais próximo, ou a sonda), mutações, `msvc-check` com
  `--all-lines -- src/video_core/renderer_vulkan/vk_pipeline_cache.cpp src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp`.
  **Windows:** a linha da capacidade no log (hipótese: verdadeira na máquina do usuário); Ocarina andando: contagem de
  `Unresolved buffer-backed texture expression` (esperado zero), `Buffer-backed texture operation or type`, `needs the
  null descriptor` (esperado zero), `aggregate descriptor limits`, `sampling a null view`, `rejected (no pipeline ...)`
  por segundo, e a imagem; FE abrindo, com o número de descritores amostrados igual ao de antes.
- **Deixas do revisor:** S13b-D1 incorporada (custo acima; a frase "sem custo novo por draw" de S13.4 e S13.5 fica
  retirada). S13b-D2 incorporada (filtro de cor para profundidade; comparação desligada declarada). S13b-D3 incorporada
  (aspecto da view efetiva e o caso de stencil; a revisão do diff confere que `make_sampled` passa os valores reais).
- **Pare se:** o aspecto da view efetiva não estiver acessível em `make_sampled` sem mudar o `ImageView`; a seleção
  não couber numa função pura sem redeclarar o que `make_sampled` decide; ou a capacidade não chegar ao `host_info`.

### S13.12 Relato: delta de S13-B1, a soma do viés depois dos `Phi` (codador, 2026-11-10; `3e6c734`, sobre `1d6198b`)

Pedido S13.8, classe localizada. Um commit de código (`3e6c734`).

- **Mudança.** `buffer_texture.h`: helper `IndexInsertPoint(block, at)`, que devolve a posição de `at` ou, se `at` é um `Phi`,
  a primeira instrução que não é `Phi` no bloco (o mesmo `find_if_not(..., IR::IsPhi)` de `ssa_rewrite_pass.cpp:335`).
  `Materialize` (usado por `Find` e por `FindForUse`) e o ramo B2 (`FindSelectedAddress`) passam a inserir ali. No B2 e no
  `FindForUse` o `at` é o load, nunca um `Phi`, então para eles nada muda; o helper é o mesmo pelos três lugares que S13.8
  lista. O `Phi` de índices que o `FindRaw` cria continua onde estava (`PrependNewInst(block->begin())`), sem mudança.
  Domínio: a soma fica no bloco do `Phi` do handle, antes de qualquer uso que não seja `Phi`; os operandos (o índice
  rastreado, que domina o bloco, ou o `Phi` de índices do mesmo bloco) vêm antes dela.
- **S13-D1.** `texture_pass.cpp`: a linha por programa diz `[BufferTexture] handles resolved: ...` no lugar de
  `program accepted`; a recusa continua `program refused`.
- **Teste novo** (`The record bias of a Phi of handles never lands among the Phi of its block`, `[buffer-texture-forms]`):
  campo 48 com passo 32 (viés 1), handle `Phi` usado pela amostra e por uma comparação (`ConditionRef`), outro `Phi` vivo
  (`Reference`) na frente dele no mesmo bloco; índices iguais e diferentes (`GENERATE`). Roda `TexturePass` e
  `DeadCodeEliminationPass`, confere que os dois `Phi` seguem vivos, que nenhum bloco tem `Phi` depois de instrução comum,
  que `VerificationPass` não lança, e que a amostra lê `IAdd32(índice ou Phi de índices, 1)` com campo 16. Lacuna local:
  o caso não confere a posição do `Phi` de índices em si (fora do pedido).
- **Medido (eu, uma rodada).** `ir_suite.sh '[buffer-texture-forms]'`: 11 casos / 457 asserções (eram 10 / 421; o novo tem
  36). Com os vizinhos do S13.3: 16 / 895. `buffer_texture_mutants.py`: **38 de 38 derrubadas por asserção** (as 36 de antes
  e duas novas: `bias-among-phi`, a soma de volta na frente do `Phi`, e `index-insert-ignores-phi`, o helper sem o desvio
  do `Phi`); as duas novas caem só no caso novo, nas duas seções, na asserção da ordem dos `Phi`; controle 0 de 11.
  Sonda `native-texture-handle-probe`: 868 programas, 716 ok, 129 e 23 como antes, 0 `Unresolved`, formas iguais ao
  S13.3. `msvc-check 1d6198b`: 3 verificados, 0 achados.
- **Não compilou na nuvem:** nada da lista. **Só o Windows confirma:** a linha `[BufferTexture] handles resolved` num log real.

### S13.13 Parada do S13b: o aspecto da view efetiva não chega a `make_sampled` (codador, 2026-11-10; sobre `70b8c0c`)

Parei antes de codar, na primeira condição do "Pare se" de S13.11. Nenhum commit de código.

- **Verificado:** o aspecto da view é calculado só no construtor, numa variável local
  (`vk_texture_cache.cpp:2520`, `const VkImageAspectFlags aspect_mask = ImageViewAspectMask(info);`), e serve para o
  `subresourceRange` e para o swizzle. Ele não fica guardado: os membros de `ImageView` (`vk_texture_cache.h:482-502`) não
  têm aspecto, e o `AspectMask()` de `vk_texture_cache.h:345` é da classe `Image` (o aspecto da imagem inteira, que num
  formato combinado é profundidade + stencil).
- **Por que não dá para recalcular em `make_sampled`:** para `D24_UNORM_S8_UINT`, `D32_FLOAT_S8_UINT` e
  `S8_UINT_D24_UNORM` o aspecto depende de o swizzle **do guest** ter `R` (`vk_texture_cache.cpp:308-330`). O
  `ImageViewBase` guarda `format`, `type`, `range` e `flags` (`image_view_base.h:40-44`), não o swizzle do guest. O
  `Swizzle()` público do `ImageView` é o mapeamento já transformado (`ConvertGreenRed` e `SanitizeDepthStencilSwizzle`,
  `vk_texture_cache.cpp:2533-2536`). Inverter isso duplicaria a decisão do construtor por engenharia reversa, e é
  justamente o caso S13b-D3 (view só de stencil de formato combinado). Para os formatos não combinados o formato basta,
  mas a regra perderia o caso que o revisor pediu.
- **As outras duas condições não pararam:** a capacidade chega ao `host_info` (`device.HasNullDescriptor()` já é
  usado no Vulkan; o `host_info` é montado com o `device` em `vk_pipeline_cache.cpp:505-531`), e a seleção cabe numa
  função pura com as entradas de S13.11.
- **Para o planejador decidir (hipótese, não escolhi):** o menor caminho que vejo é o `ImageView` guardar, por valor, o
  aspecto que o construtor já calcula, com um acessor `const`. Isso toca os quatro construtores
  (`vk_texture_cache.h:403-408`; o da view nula e o de buffer teriam de declarar o seu valor, e a view nula está na lista
  do "não muda"). Muda o `ImageView`, então é decisão de desenho.
- **Rodou:** nada além de leitura. Sem harness, mutação ou `msvc-check` (nenhum código).


### S13.14 Parecer do delta de S13-B1 sobre `70b8c0c` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum no S13. **S13-B1 fechado; S13-D1 atendida.**
Faixa: `1d6198b..3e6c734`, contra S13.8 e relato S13.12. Leitura em `68b27ad`, cujo acréscimo após o
commit solicitado é apenas o relato da parada S13b (S13.13), fora desta revisão.

`Tracker::IndexInsertPoint` escolhe a primeira instrução não-Phi quando o handle é Phi. Assim, `Materialize`
insere a soma depois da sequência inicial completa, incluindo o Phi de índices criado por `FindRaw`, e antes
quanto necessário dos usos de textura. Para os loads de `FindForUse` e B2, preserva a inserção anterior ao load.
O Phi de índices não mudou de lugar. O resultado respeita `ValidatePhiNodes` e a coleta dos Phi iniciais em
`PatchPhiNodes`; a correção não altera o índice calculado nem os descritores.

O teste novo chama `TexturePass` e DCE reais, mantém o Phi do handle e outro Phi vivos, exercita índices iguais
e diferentes, confere a ordem em todos os blocos e chama `VerificationPass`. Também confere a soma de 1,
os operandos do Phi de índices, uma única amostra e campo 16. As mutações `bias-among-phi` e
`index-insert-ignores-phi` recolocam exatamente a ordem defeituosa e, conforme o registro, caem por asserção
no caso novo. A ressalva do relato sobre não testar separadamente a posição do Phi de índices não deixa
S13-B1 descoberto: a asserção geral de ordem e o verificador cobrem a invariante requerida.

A linha `handles resolved` substitui `program accepted` no mesmo ponto do passe e resolve S13-D1 sem prometer
sucesso nas etapas seguintes. Contagens do relato conferidas com o registro e o diff: 11/457, vizinhos 16/895,
38/38 mutações, controle 0/11; sonda 868, 716 ok, zero `Unresolved`, demais recusas preservadas; MSVC-check 3/0.
Não houve mudança de código após `3e6c734` na árvore lida.

- **Mecânica `70b8c0c`:** aprovada por leitura. A armadilha de `AGENTS.md` 11 distingue histórico raso de perda
  de commits por meio de fetch do histórico e teste de ancestralidade, preservando o branch local em vez de
  recomendar reset destrutivo. O `--unshallow` aplica-se ao clone raso descrito no texto.
- **Fora do diff:** nada novo. A parada de S13b em S13.13 segue com o planejador; não foi avaliada como delta
  de desenho neste parecer.

**Rodou:** só leitura do diff, chamadores, verificador/backend, teste, mutações, relato e registro; mecânica
AGENTS 11; `git diff --check` nos documentos.
**Não rodou:** harnesses, mutações, sonda e compilação já relatados em `3e6c734`, sem divergência que justifique
repetição. Nenhum jogo ou validação Vulkan. A linha `handles resolved` num log real continua pendente do Windows.

### S13.15 Emenda ao desenho fechado do S13b: o `ImageView` guarda o aspecto com que foi criado (planejador, 2026-11-10; sobre `705f557`)

Resposta à parada S13.13 (conferida no código: `vk_texture_cache.cpp`, primeiro construtor de `ImageView`, calcula
`aspect_mask = ImageViewAspectMask(info)` numa variável local; `vk_texture_cache.h`, a classe não o guarda). **Vale junto
com S13.11; onde as duas divergem, vale esta.** Não volta ao revisor antes de codar: é a alternativa que o próprio parecer
S13.10 sugeriu em S13b-D3 ("aproveitar a informação da criação da view"), e a revisão do diff a confere.

- **Decisão:** o `ImageView` do Vulkan ganha um membro com o aspecto que o construtor já calcula, por valor, e um
  acessor `const`. Os construtores que criam view de imagem o preenchem com o valor calculado; o da view nula e o de
  buffer deixam zero ("sem aspecto"). **A view nula não muda de comportamento:** só ganha o campo zerado.
- **Regra de profundidade na função pura (substitui o item 3 de S13.11 nesse ponto):** um descritor com profundidade usa
  a view do registro **se e só se** o aspecto guardado é exatamente profundidade **e** `SupportsDepthComparison()` é
  verdadeiro. O segundo já existe no `ImageView` e é o recurso de formato que a regra do Vulkan exige
  (`VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT`, lido em `vk_texture_cache.cpp` no mesmo construtor). Fora
  disso, nulo, contado pelo aviso existente. As entradas da função pura passam a ser: tipo e profundidade do descritor,
  "tem handle do tipo", "formato inteiro", aspecto guardado e "suporta comparação de profundidade".
- **Testes a mais na matriz:** profundidade com suporte (usa); profundidade sem suporte (nulo); stencil de formato
  combinado (nulo); aspecto zero (nulo). Mutações: suporte ignorado; aspecto ignorado.
- **Não muda:** o que cada construtor cria; o substituto da view nula; o OpenGL (`gl_texture_cache` não entra: a
  capacidade fica falsa lá e as formas novas não são aceitas).
- **Pare se:** algum construtor não tiver o aspecto calculado no ponto em que cria a view (teria de recalcular); ou o
  campo novo mudar o tamanho de algo que é copiado em caminho quente de forma medível (dizer no relato).

### S13.16 Relato: S13b, profundidade e `ColorArray2D` no caminho de textura em buffer (codador, 2026-11-10; `33d4fc5..abe8179`)

Pedido: S13.11 com a emenda S13.15. Cinco commits de código, nesta ordem para que nenhum ponto do `git bisect` aceite as
formas novas com a seleção de view antiga:

- `3046a90`, **o `ImageView` guarda o aspecto:** membro `view_aspect_mask` e acessor `ViewAspectMask()`
  (`vk_texture_cache.h`). O primeiro construtor o preenche com o `ImageViewAspectMask(info)` que já calculava; o que recebe
  `slot_images` delega para ele; o de buffer e o da view nula ficam com zero. Nada do que os construtores criam muda. O
  nome não é `aspect_mask` porque o parâmetro de `MakeView` tem esse nome (C4458). Tamanho: 4 bytes a mais por `ImageView`,
  que mora num `SlotVector` e não é copiado por draw (só se move quando o vetor cresce). Não medi.
- `135fd4f`, **seleção da view como função pura:** `video_core/texture_cache/buffer_texture_view.h`,
  `SelectBufferTextureView`. Entradas: profundidade do descritor, registro vazio, "tem handle do tipo", "formato inteiro",
  aspecto guardado (`ViewAspect`: nenhum, cor, profundidade, stencil, os dois) e "suporta comparação de profundidade".
  Saída: usar a view, ou nulo com o motivo (registro vazio, inteiro, sem handle do tipo, aspecto que não é profundidade,
  sem comparação). `make_sampled` (`pipeline_helper.h`) a chama com os valores reais: `desc.is_depth`, o id nulo, o
  `Handle(desc.type)`, `IsPixelFormatInteger(image_view.format)`, `ViewAspectMask()` (convertido por `ToViewAspect`) e
  `SupportsDepthComparison()`. O aviso de sempre ("sampling a null view") ganha a profundidade do descritor, o aspecto e o
  motivo; o registro vazio continua sem aviso, como antes.
- `dc6428c`, **tabela declarada no tradutor:** `BufferTexture::Support` em `buffer_texture.h`, usada por `MakeInst`.
  Aceitos sempre: `SampleImplicitLod` e `SampleExplicitLod` de `Color2D` e `ColorCube` sem profundidade (o de antes). Só com
  `support_null_descriptor`: os mesmos de `ColorArray2D` sem profundidade, e `SampleDrefImplicitLod` e
  `SampleDrefExplicitLod` de `Color2D` com profundidade; sem a capacidade, a recusa diz "Buffer-backed texture <op> of type
  <n>[ with depth] needs the null descriptor". O resto (Dref de array, Dref sem profundidade, amostra com profundidade sem
  Dref, gather, fetch, gradiente, 3D, `ColorArrayCube`, cubo com Dref) continua com "operation or type". Campo novo
  `HostTranslateInfo::support_null_descriptor`, falso por padrão.
- `26f9478`, **capacidade no Vulkan:** `vk_pipeline_cache.cpp` preenche o campo com `device.HasNullDescriptor()` e loga
  `[BufferTexture] handles supported|unsupported, null descriptor present|absent (array and depth-compare forms
  accepted|refused)`. O OpenGL não monta o campo (fica falso).
- `abe8179`, **sonda:** lista cada par (operação, tipo, profundidade) dos programas recusados com o veredito da própria
  `Support`; capacidade ligada a menos que `NULL_DESCRIPTOR=0` (README atualizado).

**Lacunas locais decididas.**
- A função pura não recebe o tipo do descritor: "tem handle do tipo" já é a pergunta que o tipo faz, e nenhuma regra
  de S13.11 ou S13.15 depende do tipo além disso.
- Um descritor sem profundidade continua aceitando qualquer aspecto, como antes do S13b (inclusive profundidade e
  stencil).
- O motivo do nulo virou um enum, para o aviso dizer qual regra agiu.
- A tabela do tradutor fica no `buffer_texture.h`, para o harness de mutação existente cobri-la.

**Medido (eu, uma rodada cada).**
- `ir_suite.sh '[buffer-texture-forms]'`: 14 casos / 601 (eram 11 / 457). Os três novos:
  - os quatro pares novos, com e sem capacidade;
  - um descritor por par (tipo, profundidade), mais o de antes sem capacidade;
  - 13 formas fora da tabela, com e sem capacidade, inclusive a consulta de altura ("queries beyond width").
- `'[buffer-texture-view]'` (novo): 1 caso / 493. São os casos nomeados de S13.11 e S13.15 e a matriz de 160 combinações
  contra a regra escrita.
- Com os vizinhos do S13.3: 20 / 1532.
- O commit intermediário `135fd4f` passou sozinho: 12 / 950.
- **Mutações:**
  - `buffer_texture_mutants.py` derruba **43 de 43 por asserção**, com controle 0 de 14. São 5 novas: capacidade
    ignorada, Dref de array aceito, array sem a capacidade, Dref sem conferir a profundidade, amostra com profundidade
    aceita.
  - `buffer_texture_view_mutants.py` (novo) derruba **9 de 9 por asserção**, com controle 0 de 1: registro vazio usado,
    inteiro aceito, handle de outro tipo aceito, aspecto ignorado, cor, stencil e profundidade + stencil aceitos para
    profundidade, suporte de comparação ignorado, regra de profundidade em descritor de cor.
- **Sonda (868 programas do dump):**
  - com a capacidade, 716 ok e 152 param no limite da tabela, artefato do dump sem cbuf (S13.1);
  - **nenhuma recusa por operação** (eram 129);
  - sem a capacidade, 54 + 25 + 50 = 129 recusas com "needs the null descriptor" e 23 no limite.
- `msvc-check 33d4fc5`: 9 verificados, 0 achados. `--all-lines` em `vk_pipeline_cache.cpp` e `vk_graphics_pipeline.cpp`:
  2 verificados, 0 achados.

**Não compilou na nuvem.** O `msvc-check` analisou a sintaxe; nenhum deles foi compilado de verdade:
- `vk_texture_cache.cpp`;
- `vk_pipeline_cache.cpp`;
- `pipeline_helper.h` e os seus includentes `vk_*`.

**Só o Windows confirma (S13.11, "Medidas e validação").**
- A linha `[BufferTexture] handles ..., null descriptor present` no log.
- Ocarina andando:
  - `Unresolved buffer-backed texture expression` em zero;
  - `Buffer-backed texture operation or type`;
  - `needs the null descriptor` em zero;
  - `aggregate descriptor limits`;
  - `sampling a null view`, agora com o motivo;
  - `rejected (no pipeline ...)` por segundo;
  - a imagem.
- FE abrindo, com o mesmo número de descritores amostrados.
- O custo (S13.11) fica para medir no Ocarina andando, com a âncora refeita.

### S13.17 Conferência do planejador sobre o relato S13.16 (2026-11-10; sobre `fcbaa44`)

Leitura do relato, do `git diff --stat` de `33d4fc5..abe8179` e do diff de `pipeline_helper.h` (o ponto que a nuvem não
compila); nenhum teste repetido (contagens do relato e do `validation-log.md` batem).

- **Fiel a S13.11 e S13.15.** Cinco commits de um efeito cada, na ordem que impede um ponto do `git bisect` de aceitar as
  formas novas com a seleção antiga; títulos dizem o efeito.
- **`make_sampled` (lido):** passa à função pura os valores reais do registro (`desc.is_depth`, id nulo,
  `Handle(desc.type)`, formato inteiro, `ViewAspectMask()`, `SupportsDepthComparison()`). Para descritor sem
  profundidade o resultado é o de antes: registro vazio sem aviso, inteiro ou sem handle do tipo → nulo com aviso. O
  aviso agora diz o motivo.
- **Sonda:** nenhuma recusa por operação com a capacidade (eram 129); sem ela, as 129 voltam com a mensagem própria. Os
  152 programas param no limite da tabela, que é artefato do dump sem cbuf: **quantos viram pipeline de verdade só o
  Windows diz.**
- **Para o revisor olhar primeiro:** (1) a função pura não recebe o tipo do descritor (lacuna local declarada: "tem
  handle do tipo" responde por ele); (2) descritor sem profundidade continua aceitando view de profundidade ou stencil,
  como antes; (3) `vk_texture_cache.cpp`, `vk_pipeline_cache.cpp` e `pipeline_helper.h` só passaram pela análise de
  sintaxe.


### S13.18 Parecer do diff sobre `be2e2b5` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. Faixa `33d4fc5..abe8179`, contra S13.11 com a emenda S13.15;
conferidos relato S13.16 e pontos S13.17. Sem mecânicas neste lote.

A tabela `BufferTexture::Support` aceita exatamente os quatro pares novos com `support_null_descriptor`,
preserva os pares antigos e recusa os demais; `MakeInst` mantém as restrições de renderer/estágio e os limites.
A montagem Vulkan usa `Device::HasNullDescriptor()`; o campo começa falso nos demais consumidores.
A substituição por instrução indexada preserva os argumentos das amostras, inclusive Dref e coordenada de array,
e usa o caminho de emissão SPIR-V já existente para essas operações.

A emenda foi aplicada no ponto responsável: `view_aspect_mask` recebe o mesmo valor usado para criar as views.
O construtor delegado herda esse valor; buffer e nulo deixam zero. Não há mudança na criação nem no lifetime.
`ToViewAspect` preserva a distinção entre profundidade, stencil e ambos, e `make_sampled` passa os dados reais
à seleção pura. Dref só conserva a view com aspecto exatamente de profundidade e suporte de comparação;
na rota habilitada o fallback permanece `VK_NULL_HANDLE`, sem alcançar a imagem substituta defeituosa.

Os três pontos do planejador foram conferidos:
- O tipo não precisa ser argumento adicional da função pura: `has_handle` vem de `image_view.Handle(desc.type)`.
  Não há decisão posterior que necessite novamente do enum de tipo.
- Sem profundidade, as regras permanecem as anteriores (vazio, formato inteiro e handle ausente), inclusive a
  aceitação de outros aspectos. Isso não acrescenta uma restrição aos pares antigos. O TSC e `HandleFor` permanecem
  conforme a decisão explícita de S13.11.
- A ligação Vulkan foi conferida por leitura, não executada. A análise de sintaxe relatada não substitui o build
  real nem a validação da imagem. Essa limitação permanece expressa como pendência do Windows.

`Descriptors::Add` distingue tipo e profundidade; `buffer_handles` guarda o resultado por endereço do descritor,
com tabela compacta própria. A memoização em `PushImageDescriptors` é reiniciada por descritor. Não se encontrou
reuso da decisão de uma amostra comum para Dref ou de 2D para array por causa desta extensão.

Testes e mutações cobrem os pares aceitos/recusados, capacidade desligada, separação dos descritores e matriz de
160 entradas da seleção, incluindo stencil e suporte de comparação ausente. Contagens conferidas no registro:
14/601, seleção 1/493, vizinhos 20/1532; mutações 43/43 e 9/9 por asserção, controles 0/14 e 0/1; análise de sintaxe
9/0 e 2/0. Não há código posterior à faixa que invalide esses resultados. A sonda mostra zero recusa por operação
com a capacidade, não 152 pipelines funcionais: os cbufs ausentes ainda impedem validar os limites reais.

- **[D] S13b-D4:** o log de `PipelineCache` escolhe “array and depth-compare forms accepted” só por
  `support_null_descriptor`, embora `MakeInst` também exija `support_buffer_texture_handles`. Com a primeira
  capacidade verdadeira e a segunda falsa, a mesma linha diz handles unsupported e formas accepted. Alternativa:
  usar a conjunção das capacidades para essa conclusão, ou dizer apenas que o requisito de nullDescriptor foi
  atendido. A recusa real continua correta e visível; é precisão do diagnóstico, não bloqueante.
- **Fora do diff:** nenhum achado novo independente. O substituto nulo preexistente continua fora da rota dos
  pares novos, conforme o desenho aprovado.

O custo segue não medido (S13b-D1): a seleção passa pelo binding e cada par pode acrescentar descritores e draws.
Manter a medida de Ocarina andando com a âncora refeita e a conferência de descritores no FE; esta aprovação não
atesta orçamento nem libera o marco de Windows. D2/D3 e a emenda foram atendidas na implementação lida.

**Rodou:** só leitura do diff, fechamento/emenda, testes/mutações, construtores, binding, caches e emissão SPIR-V;
conferência do registro; `git diff --check` da faixa e dos documentos.
**Não rodou:** nenhuma repetição de harness, mutação, sonda ou msvc-check já registrados. Nenhum build real dos
`vk_*`/`pipeline_helper.h`, validação Vulkan, jogo ou A/B; pendências de Windows são as de S13.16 e do lote do planejador.

### S13.19 Fechamento da deixa S13b-D4 (planejador, 2026-11-10; `3f4da35a`)

S13b aprovado em S13.18, sem [B]. **S13b-D4 incorporada**, como mecânica do planejador (`3f4da35a`): a linha
`[BufferTexture] handles ..., null descriptor ... (array and depth-compare forms ...)` de `vk_pipeline_cache.cpp` só
conclui "accepted" com as duas capacidades, como `MakeInst` exige. `msvc-check --all-lines` no arquivo: 1 verificado, 0
achados. Vai à revisão no próximo lote. O custo (S13b-D1) continua por medir, no Ocarina andando.


### S13.20 Parecer da mecânica S13b-D4 sobre `3f4da35` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. S13b-D4 atendida: a conclusão do log em `vk_pipeline_cache.cpp`
usa a conjunção de suporte a handles e `nullDescriptor`, coerente com `MakeInst`.
**Fora do diff:** nada. **Rodou:** só leitura e `git diff --check`. **Não rodou:** análise de sintaxe já registrada
(1 verificado, 0 achados), sem repetição; build e linha real continuam no lote Windows.

### S13.21 Parecer de exame de rotina do caminho quente sobre `4a442d6` (revisor, 2026-11-10)

**Veredito:** S13 e S13b continuam `aprovado`. [B] abertos: nenhum. Nenhum erro crítico novo nas áreas lidas. Duas
deixas, a primeira de **prioridade alta**: é a candidata mais forte, pela leitura, ao 1 FPS e à memória de
`ocarina-plan.md` O0.22, e o primeiro log do Ocarina com S13b a confirma ou derruba sem partida extra.
Pedido do usuário: auditoria de rotina do caminho quente, sem testes pesados. Alcance e método em
`history/audit-2026-11-10.md` 5.

- **[D] S13b-D5: o bind de uma tabela de texturas em buffer custa, por draw, na proporção do tamanho da tabela, e o
  S13b leva a maioria dos draws do Ocarina para esse caminho.** Verificado por leitura em `4a442d6`:
  1. **Por descritor, a cada draw** (`vk_graphics_pipeline.cpp`, `ConfigureImpl`, `read_handle` com índice 0 e
     `buffer_handles`): dois `Read<u64>` da raiz, `IsFullyMappedRange`, `GetSubmappedRange`, um
     `buffer_cache.DownloadMemory` por faixa, `ReadBlockUnsafe` da tabela inteira (`span`) e a comparação byte a byte com
     a cópia guardada. A guarda `buffer_texture_desc != &desc` não reaproveita nada entre descritores da mesma tabela, e o
     S13b cria um descritor por par (tipo, profundidade) e por estágio: tudo se repete para cada um.
  2. **Por draw:** `views` e `samplers` são zerados até `num_image_elements` e `num_textures` (soma de todos os `count`),
     mesmo com os blocos compactos sem expandir; `PushImageDescriptors` copia `count` entradas de 24 B por descritor
     para a fila (`AddEntries`), no melhor caso.
  3. **Na máquina do usuário esses layouts vão pelo caminho `set`** (medido nos logs de `8dc7044`: `buffer 0/s`; passam
     do limite de push). `ConfigureDraw` compara e copia a carga inteira e, no worker, pega um conjunto novo e grava
     **todas** as entradas (`UpdateDescriptorSet`) sempre que uma entrada qualquer muda (basta o deslocamento de um
     buffer uniforme) ou o pipeline volta a ser ligado. Não há reaproveitamento entre draws nem entre pipelines, embora a
     tabela seja a mesma.
  4. **Memória que cresce com a tabela:** cada conjunto vivo leva todas as entradas, e o `DescriptorAllocator` de cada
     pipeline cresce de 16 em 16 até cobrir os draws entre dois ticks concluídos e não encolhe; cada par (pipeline,
     descritor) guarda a sua cópia da tabela (`BufferTextureHandles`: bytes, handles, tabela compacta e as entradas
     escritas); a fila de entradas cresce até 8 fatias de 2 milhões de entradas (384 MiB).
  5. **`count` só tem o limite do dispositivo** (`texture_pass.cpp`: `size / stride` contra os máximos de amostradores
     do conjunto); o passo no Ocarina é 96 B e o tamanho da tabela não está em nenhum log.
  - **Medido (usuário, `2026-11-10-pai-alcance-8dc7044`, um relatório por partida):** no FE o caminho pega 38 draws/s
    de 10,9 mil, com ~57 KB de carga por draw (~2,4 mil entradas), e os downloads da tabela custam 21 a 65 µs cada (29 a
    57/s). No Ocarina antes do S13b: `set` 164/s e nenhum download de tabela.
  - **Hipótese:** com 129 de 152 programas passando a usar a tabela, isso vira o custo dominante por draw do Ocarina
    (1 FPS a ~2,8 mil draws por quadro são ~350 µs por draw) e a origem de boa parte dos ~9 GB. Não é [B] porque o custo
    não está atribuído: uma partida, sem log, num build com o passo 2 de 7.5-D2 ainda aberto e sem cache de pipelines.
    Atribuído e acima do orçamento, passa a [B] contra o S13b como padrão (`AGENTS.md` 2 e 4).
  - **O que decide, no primeiro log com `EDEN_BACK_THREAD_STATS=1`:** linha `Back thread descriptors` (`set` por
    segundo; KB copiados, comparados e atribuídos por draw: dividir por 24 B dá as entradas); `Back thread tables and
    ranges` (downloads da tabela por segundo e µs de cada; elementos por tabela); spans `handles`, `resolve`, `push
    images`, `desc compare`, `desc record`; `Vulkan worker: busy`; `WaitWorker`; e as linhas `Descriptor payload grown`
    e `Payload overflow`.
  - **Alternativa, do mais barato ao que resolve:** (a) validar, baixar e ler a tabela uma vez por draw e por tabela, não
    por descritor (localizada); (b) uma decodificação por conteúdo da tabela, partilhada entre descritores e pipelines
    (tira o item 4 e a comparação repetida); (c) os arrays da tabela num conjunto próprio, escrito uma vez por versão da
    tabela e dos bancos e só ligado nos draws seguintes: é o que tira o custo por draw, e é desenho de classe contrato
    (muda o layout e o SPIR-V emitido). Antes de desenhar (c), ver como o Fritchii liga essa tabela (43 FPS na mesma sala,
    `ocarina-plan.md` O0.22; `AGENTS.md` 4, forks primeiro).
- **[D] S13b-D6 (deduzido, sem ocorrência):** `UpdateDescriptorQueue::Acquire` dobra a fatia uma vez por chamada e
  recomeça do início; se um único draw pedir mais entradas do que a fatia já dobrada, o `ASSERT_MSG` só grava a linha e
  as escritas passam do fim da fatia (na última das 8, do fim do vetor). Pede um draw com mais de ~1 milhão de entradas,
  que o limite de `texture_pass.cpp` permite num dispositivo que anuncie esse máximo e nenhuma tabela conhecida tem.
  Alternativa: recusar o programa cuja soma de entradas não cabe na fatia máxima, com a mensagem contada como as outras.
- **Fora do diff:** nada crítico. Com as estatísticas ligadas, o laço da thread de trás lê o relógio uma vez por entrada
  do anel (`BackLoopImpl`); no Ocarina são ~2,1 milhões de entradas por segundo, logo a medida pesa mais lá do que os
  ~0,5 FPS medidos no FE (hipótese, não medido).

**Rodou:** só leitura do código e dos logs de referência (`docs/logs/2026-11-10-pai-alcance-8dc7044`, partidas `091218`
e `092024`); nenhum harness, mutação ou sonda. **Não rodou:** nada que meça o Ocarina com S13b (não há log desse build);
o tempo do `UpdateDescriptorSet` e a memória dos conjuntos são do driver e só o Windows mostra.

### S13.22 Decisão do planejador sobre S13b-D5 e pedido de leitura do Fritchii (2026-11-10; sobre `3d4aa69`)

O exame de rotina S13.21 dá a candidata mais forte, por leitura, aos sintomas de `ocarina-plan.md` O0.22 (minutos em
preto, 1 FPS, ~9 GB a mais): o bind de uma tabela de texturas em buffer custa por draw na proporção do tamanho da tabela,
e o S13b levou a maioria dos draws do Ocarina para esse caminho. A segunda leitura do usuário (O0.22: a espera se
repete com o cache em disco, GPU a 4,5%, sem shader em construção, e as correções do passo 2 não mudaram nada) é
coerente com isso e afasta a compilação e o passo 2. **Grau: hipótese; o primeiro log com S13b decide.**

- **S13b-D5: incorporada como item aberto de prioridade alta (S13c).** Nenhum código antes do log: as linhas que S13.21
  lista (`Back thread descriptors`, `Back thread tables and ranges`, os spans `handles`, `resolve`, `push images`) dizem
  se é isso e de que tamanho é a tabela.
- **Se o log confirmar, a ordem é:** (a) ler a tabela uma vez por draw e por tabela, não por descritor (localizada,
  barata, ganho de um fator pequeno); (c) tirar o custo por draw, que é desenho. **Antes de desenhar (c), a leitura do
  Fritchii** (`AGENTS.md` 4, forks primeiro): ele roda a mesma sala a 43 FPS com 4,9 GB.
- **Pedido de leitura, sem código, que pode correr em paralelo com a espera do log (codador):** em `Frizti/Fritchii`
  (e `zortos293/lichii`, branch `nx2`), como um handle de textura vindo de storage chega ao draw: onde o programa de
  handle é avaliado (`EvaluateHandleProgram`, `Info::handle_programs`), quantas texturas são ligadas por draw (só as que
  o draw usa, ou a tabela inteira), que layout de descritores isso dá, o que é guardado entre draws, e o que custa por
  draw. Entrega: uma seção neste doc com o mecanismo, com arquivo e símbolo, a comparação com o nosso
  `BufferTextureHandles` e `PushImageDescriptors`, e uma estimativa honesta do porte (arquivos, o que muda de interface,
  o que os nossos testes de tabela compacta e o FE perderiam ou ganhariam). Sem proposta de desenho fechada: é
  insumo para o planejador.
- **S13b-D6: incorporada, baixa.** Recusar o programa cuja soma de entradas não cabe na fatia máxima da fila; entra
  junto com o que sair de S13c, porque mexe no mesmo limite.
- **O que derrubaria a hipótese:** o log mostrar `set` por segundo baixo e os spans de tabela pequenos durante o preto e
  na cena; aí os 2 minutos e o FPS estão noutro lugar e a memória também.

### S13.23 S13c confirmado: a tabela do Ocarina tem 180 mil registros e é ligada inteira a cada draw (planejador, 2026-11-10; build `fe5aea3`; partida `20261110-182916`; zip `vibeden-logs-20261110-183408`; perfil de CPU do usuário)

**Medido, uma partida, perfil `base`** (log em `docs/logs/2026-11-10-ocarina-s13b-fe5aea3/`), mais um perfil de CPU do
Visual Studio tirado pelo usuário na mesma cena. A hipótese de S13.21 (S13b-D5) está confirmada e é maior do que parecia.

| O que o log mostra, na cena 3D | Valor |
| --- | --- |
| FPS, de 70 s a 264 s do log | 0,0 a 0,3 (um pico de 0,8) |
| draws por segundo | 139 |
| tempo da thread de trás por draw | **7.145 µs** (no FE, 11 µs) |
| spans, % do tempo | `handles` 63,7%; `push images` 23,6%; `buffers` 5,4% |
| tabela compacta | **180.225 elementos**, refeita 99 vezes por segundo, "100% changed" |
| entradas de descritor reservadas por draw | **540.702** (três descritores × 180.225), ~3 MB atribuídos por draw |
| `Payload overflow` da fila de descritores | 2.422 linhas (a fila de 2 milhões de entradas enche a cada três draws) |
| recusas | **10** `Unresolved ... Phi` e uma recusa por tamanho de tabela (corrigido em S13.28; eu tinha escrito zero); zero `operation or type`, zero `needs the null descriptor`; `null descriptor present` |

- **O perfil de CPU concorda (usuário, Visual Studio):** a thread de trás inteira (24,4% do processo) está em
  `GraphicsPipeline::ConfigureImpl`: a lambda que decodifica a tabela (16,8%), `PushImageDescriptors` (6,2%),
  `CompactTextureTable::Build` (3,0%), mais `memcpy` e `memset`.
- **Tempos do usuário:** música aos 2:23, primeiros quadros visíveis aos 2:46; memória de 5 para **15 GB**, onde
  estabiliza. Logo é custo fixo e não vazamento: cada par (pipeline, descritor) guarda a sua cópia da tabela, com os
  handles e as entradas de 180 mil elementos (S13.21, item 4).
- **Causa (verificado no log e em `texture_pass.cpp`, `MakeInst`):** o número de elementos do descritor é
  `tamanho ÷ passo` do buffer que o programa indexa. No FE isso é uma lista de luzes de ~2,4 mil entradas. No Ocarina é
  um buffer de **180.225 registros** (materiais ou instâncias), do qual cada draw usa **um** registro. O caminho de
  tabela liga os 180 mil.
- **O que isso derruba:** "ligar a tabela inteira" como modelo geral do S13b. Serve quando a tabela é pequena e o índice
  varia por pixel (FE); não serve quando a tabela é o buffer de materiais do jogo.
- **O que o S13 já provou e resolve isto:** nas formas B e B2 (111 e 86 programas de 152) o índice depende **só de
  constantes e de palavras de cbuf** (a prova de uniformidade, S13.3). Então ele é o mesmo para o draw inteiro e pode ser
  **calculado na CPU a cada draw**: lê-se um registro, liga-se **uma** textura. É o que os forks fazem (programas de
  handle avaliados por draw, S13.1), e explica os 43 FPS com 4,9 GB do Fritchii.
- **Direção (não é desenho fechado):** quando o endereço do handle é uniforme no draw (a mesma prova da forma B), o
  descritor tem **um** elemento e o handle é resolvido por draw: avaliar o índice com as palavras de cbuf do draw, ler o
  campo do registro na memória do jogo (pelo cache de buffers, se a GPU o escreveu) e ligar a textura, como um handle de
  cbuf comum. A tabela inteira fica só para índice não uniforme, **com um teto de elementos** acima do qual o programa é
  recusado e contado (hoje o único limite é o do dispositivo; cobre também S13b-D6). A forma A (54 programas) precisa
  ser lida: se o índice dela não for uniforme, cai no teto.
- **Estado do `dev` enquanto isso:** o Ocarina tem imagem certa e 0,3 FPS; antes do S13b tinha cena branca e 7 a 30
  FPS. Nenhum dos dois é jogável; não reverto o S13b, porque o conserto é em cima dele.
- **Pedido (codador; rascunho de desenho com leitura de código, `AGENTS.md` 2):** juntar a leitura do Fritchii de S13.22
  com um rascunho do mecanismo acima: onde a expressão do índice é guardada (o que o `Info` leva), quem a avalia por draw
  e com que leitura de cbuf, como o registro é lido (incluindo memória escrita pela GPU), o que muda no descritor e no
  SPIR-V (elemento único), o teto da tabela inteira e o que acontece com a forma A; testes e a medida esperada na sonda
  (quantos dos 152 programas passam a ter descritor de um elemento). Com revisão antes de codar.
- **O que derrubaria:** o índice das formas B e B2 mudar dentro do draw (a prova de uniformidade estaria errada); ou o
  registro lido na CPU divergir do que a GPU vê (buffer escrito por compute no mesmo quadro sem download).

### S13.24 Conferência da S13.23 contra o log, e uma correção (planejador, 2026-11-10; mesma partida `20261110-182916`)

O usuário pediu confirmação antes de o rascunho ir ao codador. Conferido no log e no código:

- **Todos os programas desta partida são da forma B.** As 170 linhas `[BufferTexture] handles resolved` têm
  `uniform-wrapper` e `shift-product` (937 usos no total); 133 têm também `address-select` (B2); **nenhuma** tem
  `next-record` (a forma A não apareceu nesta cena) e **nenhuma** tem recusa por falta de prova. **Corrigido em S13.28:** fora
  dessas 170 há uma linha `program refused` com `next-record 1` e dez `Unresolved ... Phi`; a forma A apareceu e é recusada. Ou seja: em todo
  programa que desenhou aqui o índice é uniforme no draw, e a direção de S13.23 cobre todos.
- **A tabela não muda entre os draws:** `bytes same as the last download 100%` em todos os relatórios da cena, sempre com
  180.225 elementos. Ler o registro na CPU a cada draw é seguro nesta cena (o risco de S13.23, "registro escrito pela
  GPU no mesmo quadro", não ocorreu aqui; o desenho ainda tem de tratá-lo).
- **A conta das entradas fecha:** `reserve` vai de 540.694 a 540.708 nas 2.422 linhas de `Payload overflow`; três
  descritores de 180.225 são 540.675, e sobram 19 a 33 entradas dos outros recursos do draw.
- **A causa no código:** `texture_pass.cpp`, `MakeInst`, `addr.count = size / source->stride`, limitado só pelos máximos
  do dispositivo.
- **Correção ao que escrevi em S13.23 (retirado):** "17,3 MB de registros de 96 bytes". O passo de 96 é o da forma A, que
  não aparece nesta partida; na forma B o produto é `índice << 5`, isto é, registros de **32 bytes**, e 180.225 deles
  são ~5,5 MiB. O número de elementos, que é o que custa, está certo; o tamanho em bytes estava errado. O texto de
  S13.23 foi acertado no mesmo commit.
- **O que não foi conferido:** que o registro lido na CPU dá a mesma textura que o caminho de tabela escolhe (só a
  implementação e a imagem dizem); o comportamento da forma A (54 programas do dump, nenhum nesta cena).

### S13.25 Rascunho de desenho do S13c: handle de tabela em buffer resolvido por draw quando o índice é uniforme (codador, 2026-11-10; sobre `5dc4596`; leitura de `Frizti/Fritchii` `f66ea63`; classe contrato; **só rascunho, sem código; espera revisão**)

Responde a S13.22 (leitura do Fritchii) e S13.23 (o pedido). Lido o código de cada afirmação nesta sessão; os `arquivo:linha` do nosso
código são de `5dc4596`, os do Fritchii de `f66ea63` (o clone raso só tem esse commit, branch `nx2`). **`zortos293/lichii` não foi relido
agora**: S13.1 já registrou o mesmo mecanismo nele (`093e264`), grau herdado. Não é desenho fechado.

#### 1. Leitura: como o Fritchii leva um handle de storage ao draw (verificado)

- **Quem constrói o programa.** `src/shader_recompiler/ir_opt/texture_pass.cpp`, `MakeInst` (≈ l. 925-985): se o rastreio de cbuf
  (`TrackCached`) falha, a expressão inteira do handle vira um bytecode por `BuildHandleProgram`/`BuildHandleNode` (l. 443-770), com
  orçamento de 4096 nós. Ops (`HandleOp`, `shader_info.h` l. 394-410): `Immediate`, `Cbuf`, `CbufDynamic`, `Storage`, aritmética e lógica de
  32 bits, comparações, `Select`, `Tee`/`Load` (subexpressão compartilhada, até 256 espaços). Lê `LoadStorage32/64/128`, `GetCbufU32(x2)` e
  `CompositeExtractU32x2`. `ShuffleIndex`, `VoteAny` e `VoteAll` viram identidade (comentário: "a value made uniform (R2UR)"), sem prova;
  `Phi` escolhe a entrada definida (ou a embaralhada); `BitFieldUExtract/SExtract/Insert` e `UClamp/SClamp` são expandidos. Falha
  (laço, opcode fora da lista) cai na busca antiga e, sem ela, lança com o opcode e o orçamento. Programas iguais são um só
  (`std::ranges::find(programs, code)`).
- **O que o `Info` leva.** `Info::handle_programs` (`std::vector<std::vector<u32>>`, `shader_info.h` l. 378) e, em **cada** descritor
  (`TextureDescriptor`, `TextureBufferDescriptor`, `ImageDescriptor`, `ImageBufferDescriptor`), `u32 handle_program{~0U}`; o
  `ConstBufferAddr` também (`environment.h` l. 69). O descritor tem `count = 1`, e a identidade dele inclui o programa (`desc.handle_program ==
  existing.handle_program`, l. 1031-1073).
- **Quem avalia, e com que leitura.** `src/video_core/shader_handle_program.h`, `EvaluateTextureHandle`, chamado de
  `vk_graphics_pipeline.cpp` (l. 427-433, lambda `read_handle`), `vk_compute_pipeline.cpp` (l. 361-364) e os dois do OpenGL
  (`gl_graphics_pipeline.cpp` l. 312, `gl_compute_pipeline.cpp` l. 109). O interpretador é `Shader::EvaluateHandleProgram`
  (`shader_info.h` l. 411-490): pilha de 64 e **256 espaços zerados a cada chamada** (`std::array<u32,64> stack{}`, `std::array<u32,256>
  slots{}`). `Cbuf`: `gpu_memory.Read<u32>(cbufs[i].address + offset)`, 0 se o cbuf não está ligado. `Storage`: lê o ponteiro de base
  (`gpu_memory.Read<u64>(cbuf + descriptor.cbuf_offset)`) e depois `gpu_memory.Read<u32>(base + offset)`, 0 se a base é 0.
  O resultado é o **handle cru** (TIC, TSC); `TexturePair(raw, via_header_index)` o divide.
- **Quantas texturas por draw.** Uma por **descritor**, e um descritor por (programa, tipo da instrução): `read_handle(desc, 0)`, depois o
  caminho comum `add_view({handle.first}); add_sampler(handle.second)` (l. 793-797 do nosso, igual no deles). Só o que o draw usa; nunca a tabela.
  O tipo vem da instrução (`handle_program_types`, l. 1214-1240), e sem descritor de TIC assume `Color2D` e formato não inteiro
  (`ReadTextureTypeCached`, l. 353-364).
- **Layout.** Descritor comum de uma imagem amostrada (sem array): `DescType(count = 1)` devolve o ponteiro simples; nada de índice não
  uniforme.
- **O que é guardado entre draws.** **Nada**: nenhum cache de handle, de leitura nem de tabela; `Info::handle_programs` é imutável.
- **O que custa por draw (estimativa, hipótese).** Por descritor: o zeramento de ~1,3 KiB, o interpretador, uma leitura de memória por palavra de
  cbuf, uma de 8 bytes e uma de 4. **Sem validação**: não confere se a faixa está mapeada, nem os limites `tex_header.limit` e
  `tex_sampler.limit`, nem baixa memória escrita pela GPU (lê direto de `gpu_memory`, a visão da CPU).
- **Teste do fork.** `src/tests/video_core/texture_handles.cpp` (6 casos: descritor estático contra calculado, o cache de formato, um
  cbuf indexado por storage, a Phi que falha). Nada de tabela compacta, de exclusão ou de FE.

#### 2. Comparação com o nosso

| | Fritchii | Vibeden hoje (S13/S13b) |
| --- | --- | --- |
| o que o tradutor guarda | a expressão **do handle** inteira (bytecode) | o **endereço** do registro: `BufferTextureAddress` (`buffer_texture.h`), com `index` como valor de IR, e `BufferTextureSource{offset, stride, size, exclusions}` no descritor (`shader_info.h` l. 224) |
| prova de uniformidade | nenhuma (identidade para `ShuffleIndex`/`VoteAny`) | `UniformLoad`/`UniformExpression` (`buffer_texture.h` l. 279) e o `Tracker` (S13.3) |
| elementos do descritor | 1 | `size / stride` (`texture_pass.cpp` l. 584, `MakeInst`: 180.225 no Ocarina) |
| índice em tempo de execução | calculado na CPU, dentro do bytecode | `addr.dynamic_offset = source->index` (l. 583) vira o índice do array não uniforme no SPIR-V (l. 1010) |
| leitura do registro | 4 bytes, sem conferência | `read_handle` (`vk_graphics_pipeline.cpp` l. 507-551): confere raiz, tamanho e faixa inteira mapeada, `DownloadMemory` da **tabela inteira**, `ReadBlockUnsafe` do trecho, `TexturePair` e os limites das tabelas |
| ligação | 1 `add_view` e 1 `add_sampler` | `buffer_handles` + `add_compact_block` (l. 575-615 e 786-791): decodifica os 180 mil, monta a `CompactTextureTable`, reserva 3 × 180.225 entradas (`PushImageDescriptors`, `pipeline_helper.h` l. 380) |
| guardado entre draws | nada | `BufferTextureHandles` (`vk_graphics_pipeline.h` l. 195), reusado se os bytes são iguais; no Ocarina é refeito 99 vezes por segundo, "100% changed" (S13.23) |
| exclusões, vazio, view nula | não existem | `exclusions` e a seleção da view nula (S13b, `buffer_texture_view.h`) |
| estágios e APIs | Vulkan e OpenGL, gráfico e compute | só Vulkan gráfico (`MakeInst`: "Buffer-backed textures on this renderer or shader stage") |

**Medido no nosso log (S13.23, `20261110-182916`), que condiciona o desenho:** o `DownloadMemory` da tabela inteira custa **2 µs** por
chamada (`handle table downloads` 99/s, 2 µs, de `Back thread tables and ranges`), porque a memória não é "GPU modified"
(`DownloadBufferMemory` sai cedo com `total_size_bytes == 0`, `buffer_cache.h`). O custo de 7.145 µs por draw não está aí: está em
decodificar a tabela e em montar os descritores.

#### 3. Mecanismo proposto

**3.1 Quando um uso vira "registro único".** Em `MakeInst`, depois de `FindForUse` achar a fonte, o uso é de registro único se,
**juntas**: (a) `UniformExpression(source->index)` vale (só constantes, palavras de cbuf e a aritmética da lista de `buffer_texture.h`);
(b) o programa de índice (3.2) cabe no orçamento; (c) o uso não é uma consulta além da largura (a regra de S13b continua).
Para os usos da forma B (`FormUniformWrapper`), (a) vale por construção: o `UniformLoad` já provou o **endereço** uniforme e o índice é uma
subexpressão dele. Para a forma A e para índice vindo de `Phi`/`GetReg`/`LoadStorage`, (a) falha e o uso cai em 3.6.

**3.2 O que o `Info` leva.** Um programa **só do índice** (não do handle): `Info::index_programs` (vetor de vetores de `u32`, sem repetidos, como o
`handle_programs` do fork) e `TextureDescriptor::index_program{~0U}`, mais o mesmo campo em `ConstBufferAddr`. Não mudo o
`BufferTextureSource`: ele continua dizendo onde está o campo (`offset`, `stride`, `exclusions`), e a raiz (`cbuf_index`, `cbuf_offset`) continua
no descritor. A razão de levar só o índice, e não o handle como o fork: o `Storage` do fork refaz, sem conferir, o que o `read_handle` nosso já
faz conferindo (raiz, tamanho, faixa mapeada, limites, exclusão, view nula) e que a seleção de S13b precisa. O programa é portado do
`BuildHandleProgram` do fork (**porte próprio**: toca o descritor, `AGENTS.md` 4; origem `Frizti/Fritchii` `f66ea63`) com as ops que
`UniformExpression` aceita: `Immediate`, `Cbuf`, `CbufDynamic`, as de 32 bits, `Select`, comparações, `BitFieldUExtract/SExtract` e `Tee/Load`
só quando uma subexpressão é usada mais de uma vez. **Sem `Storage`, sem `Phi`, sem identidade para `ShuffleIndex`.**
O interpretador (`EvaluateIndexProgram`) é um cabeçalho puro novo em `shader_recompiler/`, com pilha e espaços **sem zerar** (só os usados).
O dedupe do descritor (`TexturePass::Add`, `texture_pass.cpp`) passa a incluir `index_program`; usos com programas diferentes
viram descritores diferentes, cada um com `count = 1`.

**3.3 Quem avalia por draw, e com que leitura de cbuf.** `vk_graphics_pipeline.cpp`, `ConfigureImpl`, dentro de `config_stage`: um lambda novo
(irmão de `buffer_handles`) para o descritor com `index_program != ~0U`, antes do ramo `desc.buffer_source.enabled && desc.count > 0`.
Lê as palavras com o mesmo leitor com cache de página que o resto usa (`read_handle_word`, `vk_graphics_pipeline.cpp` l. 473: `cbufs[i].address + offset`), e **recusa com
`RuntimeError`** se o cbuf não está ligado (não devolve 0 como o fork: nada falha em silêncio, `AGENTS.md` 5.1).

**3.4 Como o registro é lido (inclusive memória escrita pela GPU).** Para o registro `r = índice`: `endereço = base + source.offset + r × source.stride`
(`base` e o tamanho **atual** lidos da raiz a cada draw). Confere `r × stride + offset + 4 <= tamanho atual`, `IsFullyMappedRange` **só do
registro**, e baixa **só os bytes do registro** com `buffer_cache.DownloadMemory(device_address, 4)` (o mesmo mecanismo de hoje, em faixa
menor; se o registro foi escrito pela GPU, o `DownloadBufferMemory` baixa e espera, como hoje). `ReadBlockUnsafe` do registro,
`TexturePair`, e os mesmos limites `tex_header.limit` e `tex_sampler.limit`. Exclusão: `source.exclusions` aplicadas à palavra do registro
único; se casa, a ligação é a de elemento excluído (view nula, a regra existente da `CompactTextureTable`). Duas consequências boas:
**o draw deixa de cair com "array changed"** quando a tabela cresce (o tamanho só limita o registro lido), e `source.size` sai da identidade do
descritor no modo único (fica 0), para que um pipeline não seja refeito por tamanho de tabela.

**3.5 O que muda no descritor e no SPIR-V.** `count = 1`; `texture_pass.cpp` l. 1013 (`else`: `inst->SetArg(0, IR::Value{})`) já é o ramo
de um descritor comum, e `DescType(count = 1)` (`spirv_emit_context.cpp` l. 442) devolve o ponteiro simples. **Nenhuma mudança no backend
SPIR-V.** O índice não uniforme (`dynamic_offset`, o `nonuniformEXT` do array) some desses usos, o que também alivia o shader. A ligação
usa a `CompactTextureTable` de **um elemento** (`Build` com um par e o flag de excluído) e `add_compact_block(table, 1)`: reaproveita a
resolução de sampler, a seleção da view nula de S13b (`desc.buffer_source.enabled` continua verdadeiro) e o `FillImageViews`, **sem tocar em
`compact_texture_table.h`, em `BufferTextureSource` nem na interface com o cache de texturas**.

**3.6 O teto da tabela inteira e a forma A.** O que não é registro único continua tabela, com um **teto de elementos**:
`HostTranslateInfo::max_buffer_texture_elements`; acima dele o programa lança "Buffer-backed texture table of N elements above the cap" e
a recusa é contada (linha `[BufferTexture]`), como as outras. O valor é decisão do planejador com dados: o FE usa tabelas de ~2,4 mil
entradas (S13.23), então o teto tem de ficar acima disso; **hipótese de partida: 16.384**, a revisar com a sonda do FE. Isso cobre S13b-D6
(a soma das entradas), que passa a olhar `Σ count` com o teto. A forma A (54 programas do dump, nenhum nesta cena) usa
`next-record`; seu índice é registro único quando (a) vale. A sonda diz quantos.

**3.7 Como as outras partes se comportam.** Compute e OpenGL: **sem mudança** (a recusa de S13b fica). O cache de pipelines em disco guarda o
código e recompila: sem formato novo de arquivo. `ImageQueryDimension` (consulta de largura, `width_query`): a mesma regra, com o mesmo
programa. A tabela de S13b (pares aceitos, `buffer_texture_view.h`) **não muda**.

#### 4. Estimativa do porte (hipótese)

| Arquivo | Muda | Tamanho |
| --- | --- | --- |
| `shader_recompiler/handle_program.h` (novo) | ops e `EvaluateIndexProgram` | ~120 linhas |
| `ir_opt/buffer_texture.h` | `BuildIndexProgram` (porte do `BuildHandleNode` limitado) | ~150 |
| `ir_opt/texture_pass.cpp` | `MakeInst` (decisão, `count = 1`, sem o limite `size / stride`), `Add` (identidade), `index_programs` | ~60 |
| `shader_info.h`, `environment.h` | `index_programs`, `index_program` no descritor e no `ConstBufferAddr` | ~10 |
| `vk_graphics_pipeline.cpp` | o lambda do registro único | ~70 |
| `native_shader.cpp`, harness, sonda | casos, mutações, contagem | ~400 |

Interface que muda: **a do `Info` e do descritor** (o tradutor ao pipeline). **Não** muda a do cache de texturas, a `CompactTextureTable` nem o
backend SPIR-V. **Ganham:** o Ocarina (de 540.702 entradas e 3 MB por draw para ~3 descritores de um elemento); o FE perde nada se
as tabelas dele de ~2,4 mil ficam em tabela (a compacta continua), e ganha onde o índice é uniforme. **Perdem:** nada que o FE use hoje, se a
sonda confirmar que as tabelas dele não são de índice uniforme *(hipótese: conferir)*; um caso de compacta de um elemento deixa de ser
exercido pelo Ocarina.

#### 5. Testes e medidas

- **Unidade (`native_shader.cpp`, `ir_suite.sh`):** o `TexturePass` com índice uniforme gera descritor de **um** elemento e `index_program`; com
  índice não uniforme (`GetReg`) continua tabela; acima do teto lança; programas iguais dedupam, diferentes não; o interpretador contra uma
  avaliação independente em C++ por operação, e a mesma expressão pelos três meios (programa, `UniformExpression` e o IR); orçamento estourado
  recusa e conta. Mutações, por asserção: `UniformExpression` ignorada; índice errado por um (bias); `Cbuf` com offset errado; `Select`
  com os braços trocados; teto ignorado; descritor com o tamanho antigo.
- **Bind (função pura extraída, como S13b):** o cálculo `endereço`/limite/exclusão do registro único; casos com tabela que cresce, índice
  fora do tamanho atual, exclusão, cbuf não ligado.
- **A sonda** (`native-texture-handle-probe`), **com a decisão da tabela**, mostra por programa dos 152: **(1)** quantos passam a registro único
  em **todos** os usos, em alguns, em nenhum; **(2)** o histograma do motivo de não ser único (o primeiro opcode não uniforme: `Phi`,
  `GetReg`, `LoadStorage`, `ShuffleIndex`...); **(3)** os descritores por programa depois (distintos por (tipo, profundidade, programa))
  e o maior, contra `max_per_stage_descriptor_sampled_images`; **(4)** o tamanho do programa de índice (nós) e quantos usam `Tee`;
  **(5)** quantos usos ainda precisariam de tabela e de que tamanho (para fixar o teto). **Esperado (hipótese):** todos os usos com
  `uniform-wrapper` (111 programas em S13.3, e os 170 desta cena, S13.24) passam a registro único; a forma A é a incógnita.
- **Windows (depois do código):** Ocarina andando, o "100% changed" some, `Payload overflow` em zero, o tempo da thread de trás por
  draw de 7.145 µs para o que sobrar, **a imagem igual** à de `fe5aea3` (o conserto é por cima do S13b), FPS e a memória (de 15 GB para
  o que sobrar). FE na praça contra a âncora e o número de descritores amostrados. **Custo por draw (hipótese a medir):** por descritor,
  as leituras de cbuf, a de 8 bytes da raiz, o `IsFullyMappedRange` e o `DownloadMemory` do registro (~2 µs na medida de hoje para a tabela
  inteira); com ~3 a 6 descritores por draw, da ordem de 10 µs por draw contra 7.145 µs.

#### 6. Riscos, o que derrubaria e perguntas para a revisão

- **O que derrubaria o desenho:** o índice das formas B e B2 mudar dentro do draw (a prova de uniformidade estaria errada); a sonda
  mostrar que o índice da maioria dos usos **não** passa em `UniformExpression` (o programa só do índice não bastaria; voltaria a haver o bytecode
  do handle como no fork); ou o registro lido na CPU divergir do que a GPU vê (escrito por compute no mesmo quadro: o
  `DownloadMemory` do registro cobre, mas se isso acontecer por draw o `runtime.Finish()` dele seria pago por draw; hoje a medida diz
  zero downloads com dado, `handle table downloads` 99/s a 2 µs).
- **Risco de aparência:** o handle do registro único vem de um `TexturePair` lido na CPU, o mesmo que a tabela escolheria no índice daquele
  draw. **Só a implementação e a imagem confirmam que dá a mesma textura** (S13.24 já registra isso como não conferido).
- **Ordem entre cbuf e storage:** o cbuf do draw é lido no `ConfigureImpl`, antes de qualquer escrita da GPU no mesmo draw: igual ao
  `read_handle` de hoje.
- **Perguntas para a revisão.** (1) Programa só do índice, ou o do handle inteiro como no fork? (a escolha aqui é a primeira, por manter a
  validação e a seleção de S13b; custa um porte menor, mas exige o `UniformExpression` valer.) (2) O teto de 16.384 como ponto de partida, ou
  só recusar o que a sonda mostrar ser maior que o FE? (3) A ligação por `CompactTextureTable` de um elemento, ou um caminho direto sem
  tabela (mais código, menos reaproveitamento)? (4) Recusar o cbuf não ligado em vez de ler zero como o fork.
- **Não faz parte:** compute, OpenGL, os pares de S13b, a profundidade de Dref de array.

### S13.26 Conferência do planejador sobre o rascunho S13.25 e respostas às quatro perguntas (2026-11-10; sobre `8584609`)

Leitura do rascunho; nada rodou (não há código). O rascunho responde ao pedido de S13.22 e S13.23, com a leitura do
Fritchii e o mecanismo. O que ele acha de mais útil: **o download da tabela inteira já custa 2 µs** (a memória não é da
GPU), então os 7 ms por draw estão em decodificar e montar descritores, e é isso que o registro único tira; e **o backend
SPIR-V e o cache de texturas não mudam**. Vai ao revisor com estas respostas do planejador, para ele conferir:

1. **Programa só do índice (não o do handle inteiro, como o fork).** Sim. Mantém a validação que já temos (raiz, tamanho,
   faixa mapeada, limites, exclusão) e a seleção de view do S13b, e o porte é menor. Depende de `UniformExpression`
   valer, e o log diz que vale em todos os 170 programas da cena (S13.24). Se a sonda mostrar o contrário para uma parte
   relevante, o bytecode do handle inteiro do fork é o plano reserva, já lido.
2. **Teto da tabela inteira: 16.384 elementos como ponto de partida.** Fica acima das ~2,4 mil do FE com folga e muito
   abaixo das 180 mil do Ocarina. Acima dele o programa é recusado e contado. A sonda do dump e uma partida do FE dizem
   se alguma tabela real fica entre os dois; se ficar, o teto sobe com esse dado.
3. **Ligação por `CompactTextureTable` de um elemento.** Sim, pelo reaproveitamento (sampler, view nula, `FillImageViews`)
   e por não tocar a interface com o cache. Condição: a montagem de uma tabela de um elemento por draw tem de ser
   medida; se aparecer no span `handles`, o caminho direto sem tabela é o passo seguinte.
4. **Cbuf não ligado: ler zero, contado e logado, em vez de recusar o draw.** Aqui divirjo do rascunho. Recusar derruba
   o draw, que é o pior resultado para o jogo (`AGENTS.md` 1); ler zero é o que o fork faz e o que dá o registro 0. Não é
   silencioso: contador e linha limitada por programa, e o doc declara que nesse caso a textura pode não ser a certa.
   O revisor diz se há motivo de correção para recusar.

- **Riscos que o planejador quer ver respondidos na revisão:** a prova de uniformidade é sobre o **endereço do load**;
  conferir que avaliar só o **índice** na CPU reproduz o mesmo endereço em todos os caminhos da forma B2 (a seleção entre
  dois endereços); e que a identidade do descritor com `index_program` não multiplica descritores além do limite por
  estágio num programa com muitos usos.
- **Classe:** contrato (muda o que o `Info` leva do tradutor ao pipeline e como o handle é lido por draw).

### S13.27 Parecer do desenho do S13c sobre `2b723dc` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. O mecanismo (programa só do índice, um elemento por descritor, registro lido
por draw) serve à prioridade e cabe na estrutura: consome a prova de `buffer_texture.h` e a tabela compacta, sem tocar o
backend SPIR-V nem a interface com o cache de texturas. O fechamento decide as deixas abaixo. **Duas afirmações da
medida (S13.23 e S13.24) não batem com o log** e uma premissa do rascunho só vale por medida, não por construção.

**Medido (eu, sonda fora do repositório sobre o dump `docs/dumps/2026-11-10-ocarina-cena3d`, tradutor real até o
`TexturePass`, `Tracker::FindForUse` e `UniformExpression` reais; 868 arquivos, 152 programas com uso de tabela, 1.114
usos):**

| | Usos | Programas |
| --- | --- | --- |
| índice passa em `UniformExpression` | 614 (todos os `uniform-wrapper`; os 86 de `address-select` incluídos) | 98 com todos os usos, 13 com parte |
| índice não passa | 500, todos da forma A (`next-record`), todos `SampleDrefImplicitLod` de `Color2D` com profundidade | 54 (41 só com forma A, 13 mistos) |
| descritores de um elemento por programa todo uniforme | 1, 2 ou 3 (20, 25 e 53 programas) | 98 |
| maior expressão de índice | 7 nós | |

A forma A lê o índice de uma lista dentro de um laço: `LoadStorage32(... Phi(#0, IAdd32(Phi, #1)) ...) + 1`, com o
endereço da lista vindo de outro `Phi` de loads. É índice por iteração e por pixel, não por draw. Raiz `cb0+1312`, passo
96, a mesma raiz de usos de passo 32.

**Respostas ao planejador (S13.26):**
- **Pergunta 1, programa só do índice: de acordo.** A sonda dá 614 de 614 nos usos da forma B. O plano reserva (o
  bytecode do handle inteiro do fork) **não resolve a forma A**: o fork recusa laço, e o índice dela é um contador de laço.
- **Risco do endereço contra o índice na forma B2 (verificado em `buffer_texture.h`, `FindSelectedAddress`):** o índice
  que o `Tracker` devolve é `Select(c, registro_p, registro_q)` com a **mesma** condição `c` do endereço, os dois braços
  no mesmo campo (`arms[0]->offset == arms[1]->offset`) e o viés já somado em cada braço; `base + campo + índice × passo`
  é o endereço escolhido. A condição é subexpressão do endereço provado, logo uniforme. Vale enquanto o interpretador
  somar em 32 bits com volta, como o IR.
- **Risco de multiplicar descritores:** medido acima, 1 a 3 por programa; longe de qualquer limite.
- **Pergunta 2, teto de 16.384: de acordo**, com a ressalva de S13c-D2.
- **Pergunta 3, tabela compacta de um elemento: de acordo como primeiro passo**, com S13c-D3.
- **Pergunta 4, cbuf não ligado lê zero, contado: de acordo, e há motivo de correção.** Um cbuf desligado é ligado no
  host como o buffer nulo (verificado em `vk_buffer_cache.cpp`, `null_buffer`), então zero é o que o shader calcula hoje
  no caminho de tabela (conteúdo zero: hipótese). Recusar o draw daria resultado diferente do de hoje.

- **[D] S13c-D1 (evidência, para corrigir no doc):** verificado no log `20261110-182916`. (a) S13.23 diz "zero
  `Unresolved`": há **10** linhas `Unresolved buffer-backed texture expression Phi after 0 references` (a primeira aos
  101,97 s). (b) S13.24 diz que nenhuma linha tem `next-record`: há **uma**, `program refused ... next-record 1` aos
  63,43 s, seguida de `Buffer-backed texture array bounds or descriptor limits`. Ou seja, uma forma A apareceu e **já é
  recusada hoje** pela conferência de tamanho, antes de qualquer teto. (c) "o índice é uniforme por construção na forma
  B" (S13.25, 3.1) não decorre do código: o ramo `Select(VoteAny(true), x, _)` do `Tracker` marca `FormUniformWrapper`
  sem prova, e um `Phi` ou `Select` de handles dá índice não uniforme com a mesma marca. O que protege é a condição (a)
  avaliada por uso, e a medida acima.
- **[D] S13c-D2 (escopo): o S13c não cobre a forma A, e o fechamento precisa dizer isso com os números.** São 54
  programas do dump, todos os usos de comparação de profundidade (as sombras). Hoje pelo menos um é recusado em jogo (D1
  (b)); com o teto continuam recusados. Alternativa: abrir a forma A como item próprio, ordenado pelo efeito na imagem
  depois do S13c, e a mensagem `array bounds or descriptor limits` passar a dizer tamanho, passo, contagem e limite (hoje
  não diz qual das quatro condições falhou; `AGENTS.md` 5.6), no mesmo commit que mexe nessas linhas.
- **[D] S13c-D3 (custo por draw, sem medida no Ocarina):** verificado por leitura. A decodificação de hoje monta um
  `BufferTextureHandles` novo e o move sobre o guardado (`buffer_handles`): com um registro que muda a cada draw isso são
  alocações por descritor e por draw e a perda das entradas escritas. E os bancos reaproveitados
  (`TryReuseViewBank`, `StoreViewBank` e os de sampler) foram feitos para bancos grandes e estáveis; um banco de um
  elemento que muda a cada draw erra sempre e paga a captura. Alternativa: decodificar no lugar, como `cbuf_handles`, e
  não refazer a tabela quando o par (TIC, TSC, excluído) é o do draw anterior; blocos de um elemento fora dos bancos.
  Medida pedida no Ocarina andando: spans `handles`, `resolve` e `push images` e o `prepare draw` por draw, contra os
  26,6 µs de `8dc7044` (antes do S13b, partida `092024`, com o `query prepare` incluído).
- **[D] S13c-D4 (contrato de erro da resolução por draw):** o rascunho diz "confere" para índice fora do tamanho atual,
  registro não mapeado e handle fora dos limites, sem dizer o resultado; pelo código de hoje seria `RuntimeError` e o
  draw cai. No registro único o handle é resolvido mesmo quando o shader não chega a amostrar (uso guardado por desvio),
  o que a tabela nunca fez. Alternativa: o critério da pergunta 4 para os três casos (view nula do tipo, contador e linha
  limitada), e o fechamento escrever o resultado de cada um, porque o codador não pode decidir (`AGENTS.md` 2).
- **[D] S13c-D5 (semântica do interpretador e pontos cegos):** (a) deslocamento de 32 ou mais e campo de bits fora da
  palavra não têm resultado definido no SPIR-V; o interpretador deve seguir o que o dobrador de constantes do tradutor
  faz, e o teste "pelos três meios" cobrir esses casos. (b) Com 7 nós no maior índice, `Tee`/`Load` e o orçamento de
  4.096 não têm uso medido: podem ficar de fora. (c) `JoinTextureInfo` (vértice A com B) junta descritores sem renumerar
  `index_program`: recusar ou renumerar, com caso. (d) As palavras de cbuf do índice são lidas da memória do jogo sem
  download, como os handles comuns de hoje; se um cbuf for escrito pela GPU o índice diverge do que a tabela calculava.
  Declarar, com contador se for barato.
- **Fora do diff:** nada.

**Rodou:** leitura de S13.22 a S13.26, de `buffer_texture.h` inteiro, do `MakeInst` e da identidade do descritor em
`texture_pass.cpp`, do bind em `vk_graphics_pipeline.cpp` e `pipeline_helper.h`, de `compact_texture_table.h` e do log
da medida; a sonda acima (motivo: a premissa "por construção" não batia com o `Tracker`), que reproduz as contagens já
registradas em S13.3 e S13.11 (111 programas com `uniform-wrapper`; 500 usos com profundidade em 54 programas).
**Não rodou:** nenhum harness nem mutação (desenho sem código); o Fritchii não foi relido (grau herdado do rascunho);
a sonda lê cbuf como zero, logo não diz o tamanho das tabelas por raiz.

### S13.28 Desenho fechado do S13c: handle de tabela em buffer resolvido por draw quando o índice é uniforme (planejador, 2026-11-10; sobre `2b12b5b`)

Fecha o rascunho S13.25 com as respostas S13.26 e o parecer S13.27 (aprovado, sem [B]). **O codador lê S13.25 (mecanismo,
seções 3 a 5) e esta seção; onde divergem, vale esta.** Classe contrato. Sem mecanismo que o revisor não tenha visto:
segue ao codador sem delta.

- **Correções de evidência (S13c-D1; retirado o que estava em S13.23 e S13.24, conferido de novo no log
  `20261110-182916`):**
  - "zero `Unresolved`" está errado: há **10** linhas `Unresolved buffer-backed texture expression Phi`;
  - "nenhuma linha com `next-record`" está errado: há **uma** linha `program refused ... next-record 1`, seguida de
    `array bounds or descriptor limits`. Uma forma A apareceu na cena e já é recusada hoje;
  - "o índice é uniforme por construção na forma B" (S13.25, 3.1) não decorre do código: a marca `FormUniformWrapper`
    não é a prova. **O que decide é `UniformExpression(índice)` avaliada por uso**, e a medida do revisor (614 de 614
    usos da forma B no dump).
  O que continua de pé: os 170 programas aceitos nesta partida são todos da forma B, a tabela tem 180.225 elementos e
  as contas de entradas por draw.
- **Escopo, dito com os números (S13c-D2):** o S13c resolve os usos de índice uniforme: **614 de 1.114 usos, 98
  programas inteiros e 13 em parte** (sonda do revisor sobre o dump). **Não resolve a forma A:** 500 usos em 54
  programas, todos amostragem com comparação de profundidade (as sombras), com índice que é contador de laço por pixel.
  Esses continuam recusados (hoje pelo tamanho, depois pelo teto). Vira o item **S13d**, ordenado pelo efeito na imagem
  depois de o S13c ser medido. Um programa misto (13) continua recusado inteiro enquanto tiver um uso da forma A.
- **Decisões que mudam ou completam S13.25:**
  1. **Critério do registro único:** `UniformExpression` do índice, por uso (3.1 (a)). A marca de forma não entra.
  2. **Programa de índice sem `Tee`/`Load` e com orçamento pequeno** (o maior índice medido tem 7 nós): 64 nós; acima
     disso o uso não é registro único e cai na tabela com teto. Pilha proporcional (S13c-D5 (b)).
  3. **Semântica do interpretador igual à do dobrador de constantes do tradutor** para deslocamento de 32 ou mais e
     campo de bits fora da palavra; soma e produto em 32 bits com volta. O teste "pelos três meios" cobre esses casos
     (S13c-D5 (a)).
  4. **`JoinTextureInfo` (vértice A com B):** renumera `index_program` ao juntar os `Info`, com caso de teste; se a
     renumeração não couber sem mexer fora de `texture_pass.cpp` e `shader_info.h`, pare (S13c-D5 (c)).
  5. **Contrato de erro da resolução por draw (S13c-D4; o codador não decide isto):** cbuf do índice não ligado lê
     **zero**; índice fora do tamanho atual da tabela, registro não mapeado e handle fora de `tex_header.limit` ou
     `tex_sampler.limit` ligam a **view nula do tipo** (a mesma do elemento excluído). Nos quatro casos o draw
     **continua**, com contador por caso e uma linha de log limitada. Nenhum lança. Motivo: no registro único o handle
     é resolvido mesmo quando o shader não chega a amostrar, e um cbuf desligado já é o buffer nulo no host (S13.27).
  6. **Custo por draw (S13c-D3):** decodificar no lugar, sem montar um `BufferTextureHandles` novo por draw; não
     refazer a tabela compacta quando o par (TIC, TSC, excluído) é o do draw anterior daquele descritor; os blocos de um
     elemento ficam **fora** dos bancos reaproveitados (`TryReuseViewBank`, `StoreViewBank` e os de sampler).
  7. **Teto da tabela inteira: 16.384 elementos** (`HostTranslateInfo::max_buffer_texture_elements`), recusa contada. A
     mensagem `array bounds or descriptor limits` passa a dizer tamanho, passo, contagem e qual limite falhou.
  8. **Declarado (S13c-D5 (d)):** as palavras de cbuf do índice são lidas da memória do jogo sem download, como os
     handles comuns; um cbuf escrito pela GPU daria índice diferente do que a tabela calculava. Sem contador (não há
     ponto barato para detectar); entra no comentário e no relato.
- **Não muda:** o backend SPIR-V; `compact_texture_table.h`; `BufferTextureSource`; a tabela de pares do S13b;
  compute e OpenGL (continuam recusando); a prova e as formas do S13.
- **Testes:** os de S13.25 seção 5, mais: os quatro casos do contrato de erro, cada um com a view nula e o contador;
  `JoinTextureInfo` com dois programas de índice; deslocamento 32 e campo de bits fora da palavra pelos três meios;
  o descritor que não refaz a tabela com o mesmo par e refaz com par diferente; programa de índice acima de 64 nós cai
  na tabela. Mutações por asserção, controle 0, uma por decisão acima. A sonda com as cinco contagens de S13.25.
- **Medidas e validação:** harness e mutações; `msvc-check` com `--all-lines` nos `vk_*` tocados. **Windows:** Ocarina
  andando ~30 s, perfil `base`: FPS; tempo da trás por draw contra os 26,6 µs de `8dc7044` e os 7.145 µs de `fe5aea3`;
  spans `handles`, `resolve`, `push images`; `Payload overflow` em zero; "100% changed" some; memória do processo; a
  imagem igual à de `fe5aea3` **menos as sombras** que dependem da forma A; contagem das recusas por motivo. FE na praça
  contra a âncora, com o número de descritores amostrados. Os três braços de 7.5-D2 passam a ser medíveis depois disto.
- **Deixas do revisor:** S13c-D1 incorporada (correções acima). S13c-D2 incorporada (S13d; mensagem com os números).
  S13c-D3 incorporada (item 6). S13c-D4 incorporada (item 5). S13c-D5 incorporada (itens 2, 3, 4 e 8).
- **Pare se:** `UniformExpression` não puder ser avaliada sobre o índice que o `Tracker` devolve sem mudar o
  `Tracker`; a renumeração do `JoinTextureInfo` sair dos dois arquivos; a resolução por draw pedir estado novo no cache
  de texturas; ou o registro único exigir mudar `compact_texture_table.h`.

### S13.29 Relato: S13c, handle de tabela em buffer resolvido por draw quando o índice é uniforme (codador, 2026-11-11; `1381605..9264b4a`)

Pedido: S13.28 sobre S13.25 (seções 3 a 5); onde divergem, vale S13.28. Classe contrato. Cinco commits, nesta ordem para que nenhum
ponto do `git bisect` ligue um descritor de um elemento a um bind que ainda não o entende: `9defa0e` (o programa de índice),
`2e5549c` (o pipeline entende o descritor; nada o emite), `fc93879` (o tradutor o emite), `a66badf` (a sonda), `9264b4a` (a regra de
refazer a tabela de um elemento, nomeada para ser testada). Não toquei a forma A (S13d), o backend SPIR-V, `compact_texture_table.h`,
`BufferTextureSource`, compute nem o OpenGL.

**O que mudou.**
- **Programa de índice** (`shader_recompiler/index_program.h`, novo; porte próprio da ideia do `HandleOp` do Fritchii `f66ea63`:
  só o índice, sem leitura de storage, sem `Phi`, sem `Tee`/`Load`, 64 nós no máximo). Pilha sem zerar. **Resultado indefinido
  devolve nada** em vez de inventar valor: deslocamento de 32 ou mais, campo de bits fora da palavra (os casos que o dobrador de
  constantes rejeita, `constant_propagation_pass.cpp`), pilha que estoura ou falta, operação desconhecida, valor sobrando.
  Soma e produto em 32 bits com volta. `BuildIndexProgram` (`buffer_texture.h`) o monta do IR para as operações que
  `UniformExpression` aceita, inclusive a segunda palavra de uma leitura de 64 bits e a palavra em offset calculado; recusa o resto, índice de
  cbuf que não é constante e acima de 64 nós.
- **Tradutor** (`texture_pass.cpp`, `MakeInst`): por uso, `UniformExpression(índice)` e programa que cabe ⇒ descritor de **um** elemento com
  `index_program`, sem ler o tamanho da tabela e com `buffer_source.size = 0` (fora da identidade); programas iguais dividem descritor e
  entrada de `Info::index_programs`; o `Add` inclui `index_program` na identidade. O resto é tabela, com o teto
  `HostTranslateInfo::max_buffer_texture_elements` = 16.384. A recusa agora diz tamanho, passo, elementos e qual condição falhou (tamanho
  zero, mais de 32 bits, não múltiplo do passo, teto, e os três limites do dispositivo). `JoinTextureInfo` renumera os programas e recusa
  (lança) o descritor que nomeia um programa que não existe. A linha `[BufferTexture]` do programa diz quantos usos são registro único.
- **Pipeline** (`vk_graphics_pipeline.cpp`, `ConfigureImpl`, o lambda `single_record`): índice pelo programa com as palavras de cbuf do draw;
  raiz e tamanho **atuais** lidos a cada draw; só o trecho do registro (a palavra do handle e as palavras das exclusões) é validado, tornado
  disponível (`IsFullyMappedRange`, `GetSubmappedRange`, `DownloadMemory`) e lido; decodificado no lugar numa `CompactTextureTable` de um
  elemento (`SingleRecordHandle`), refeita só quando o par (TIC, TSC, excluído) muda (`SingleRecordKey`); os blocos de um elemento ficam fora
  dos bancos de view e de sampler reaproveitados. A parte pura é `ResolveSingleRecord` (`texture_cache/buffer_texture_record.h`).
  Contadores na linha nova `Single records (S13c)` e uma linha de log limitada (8) por caso. A linha de capacidade do `vk_pipeline_cache.cpp` diz o teto.

**Contrato de erro (S13.28 item 5), como ficou.** Cbuf do índice não ligado lê zero (contado). Índice fora do tamanho **atual**, registro
não mapeado e handle fora de `tex_header.limit` ou `tex_sampler.limit` ligam a view nula do tipo (o elemento excluído da tabela), com contador e
linha de log; nenhum lança. Registro excluído pela tag: view nula, contado à parte, sem aviso.

**Lacunas locais decididas (peço que o revisor confirme as três primeiras).**
1. **Índice sem valor definido** (deslocamento de 32 ou mais, campo de bits fora da palavra, que o item 3 manda tratar como o dobrador):
   o dobrador **lança** nesses casos (`LogicError`) e o shader de produção tem resultado indefinido; em tempo de draw não há como lançar. Tratei
   como um quinto caso do item 5: view nula, contador `index_undefined`, linha de log. Nenhum lança. É o único ponto em que decidi o
   resultado de um erro de dado; se o planejador quiser outro, é uma linha em `ResolveSingleRecord`.
2. **Cbuf da raiz da tabela não ligado:** o item 5 só fala do cbuf do índice. Tratei a raiz desligada como "registro não mapeado" (view nula,
   contador `unmapped`), não como zero e não como `ASSERT` (o caminho de tabela tem `ASSERT`).
3. **Campo de exclusão fora do registro:** é defeito do programa, não do draw; **lança** `RuntimeError`, como a tabela, e não vira view nula.
4. **O par (0, 0) do caso nulo:** a tabela de um elemento nulo é o par (TIC 0, TSC 0) excluído, que o `FillImageViews` ainda procura como a TIC 0
   (o elemento excluído da tabela também procura a TIC dele). **Hipótese:** a TIC 0 do jogo é nula ou inofensiva; só o Windows confirma (linha de erro de
   TIC inválida, se aparecer).
5. **`BitFieldUExtract` com campo de 32 bits** (ou que começa no bit 32) é definido no interpretador (a máscara cheia / zero); o dobrador faz `1U << 32`,
   indefinido em C++, e o teste não o usa como oráculo nesses operandos (está dito no código do teste).
6. **O nome** `index_program.h` (S13.25 dizia `handle_program.h`) e o `index_program.h` não está em nenhuma lista de CMake (o `shader_recompiler` não
   lista cabeçalhos); `buffer_texture_record.h` entrou na do `video_core`.
7. **Preexistente, não mexi:** `JoinTextureInfo` ignora o índice que `Add` devolve, então os `descriptor_index` das instruções do vértice B não são
   renumerados para o descritor que ficou (S13.28 item 4 pede só o `index_program`).

**"Pare se" (conferido; nenhum valeu).** `UniformExpression` avalia o índice que o `Tracker` devolve (`source->index`, com o viés somado) sem mexer no `Tracker`; a renumeração do
`JoinTextureInfo` coube em `texture_pass.cpp` e `shader_info.h`; a resolução por draw não pede estado novo no cache de texturas (o estado é do pipeline,
`SingleRecordHandle`, um deque como o `BufferTextureHandles`); o registro único não mexeu em `compact_texture_table.h` (a tabela de um elemento é a mesma `CompactTextureTable`,
e a exclusão de bancos é do pipeline, por um vetor paralelo aos blocos).

**Medido (eu, uma rodada cada; base `985ff0a`).**
- `ir_suite.sh`: `[buffer-texture-index]` 11 casos / 51.111 asserções (3 do programa e 8 da decisão do `TexturePass`); `[buffer-texture-record]` 9 casos / 87;
  `[buffer-texture-forms]` 24 casos / 51.705; `[buffer-texture-view]` 1 / 493; com os vizinhos do S13.3 (`Buffer-backed*`, `Buffer texture*`, `Texture Phi*`,
  `A repeated*`, `Texture handle tracking*`): **40 casos / 52.838**. O caso existente "Buffer-backed texture arrays retain record indices and root descriptor bounds"
  mudou: com índice constante o uso agora é de um elemento (dito no teste).
- **Os três meios** (programa, dobrador sobre os mesmos valores como imediatos, oráculo em C++) sobre 13 expressões e 8 × 8 × 5 valores cada, inclusive os
  indefinidos: o dobrador concorda onde dá valor e rejeita onde o programa devolve nada.
- Mutações, por asserção, com controle 0: `index_program_mutants.py` (novo) **17 de 17** (controle 0 de 3); `buffer_texture_mutants.py` **50 de 50** (43 de antes e as 7 do construtor,
  controle 0 de 24); `texture_pass_mutants.py` (novo) **16 de 16**, uma por decisão de S13.28 (critério, contagem, identidade, programa compartilhado, teto e seus
  limites, mensagem, renumeração) (controle 0 de 11); `buffer_texture_record_mutants.py` (novo) **25 de 25** (controle 0 de 9).
- **Sonda** (`native-texture-handle-probe`, dump do Ocarina, 868 programas, 152 com uso de tabela, 1.114 usos): **614 usos viram registro único, 500 ficam tabela**; programas com
  **todos** os usos de registro único **98**, **alguns 13**, **nenhum 41**; descritores por programa: 1 em 86, 2 em 56, 3 em 10 (o maior é 3). Todos os 614 têm programa de **12 nós** (nenhum
  `Tee` é preciso). O que impede os 500 de serem registro único: **`ConvertF32S32` + `GetAttribute` + `GetCbufF32`**, todos de passo 96 (a forma A): o índice vem de um atributo de
  fragmento convertido de float, isto é, é por pixel (a leitura de S13.27 dizia contador de laço; a conta de `GetAttribute` é o que o IR mostra). Bate com a medida do revisor
  (614 de 614 da forma B; 98 programas inteiros e 13 em parte). O tamanho das tabelas que sobram não é julgado aqui (a palavra de tamanho é de cbuf e o dump não a tem).
- `msvc-check` sobre cada faixa e `--all-lines` em `vk_graphics_pipeline.cpp` e `vk_pipeline_cache.cpp`: todos verificados, 0 achados.

**Não compilou na nuvem:** `vk_graphics_pipeline.cpp` e `.h` (só a sintaxe pelo `msvc-check`: o lambda `single_record`, a mudança dos laços de banco e o `std::deque` novo),
`vk_pipeline_cache.cpp` e `back_thread_stats.cpp` (idem). O que o harness não alcança do pipeline: a chamada real do `IsFullyMappedRange`/`GetSubmappedRange`/`DownloadMemory`,
os blocos fora dos bancos (o pareamento de `compact_single` com `compact_blocks` está só na leitura) e a contagem de `BackStats`.

**Só o Windows confirma (S13.28, "Medidas e validação").** Ocarina andando ~30 s, perfil `base`: FPS; tempo da trás por draw contra os 26,6 µs de `8dc7044` e os 7.145 µs de `fe5aea3`; spans
`handles`, `resolve`, `push images`; `Payload overflow` em zero; "100% changed" some; memória do processo; a imagem igual à de `fe5aea3` **menos as sombras** da forma A; a linha `Single records
(S13c)` (resolvidos, excluídos, e **todos os outros casos esperados em zero ou quase**: se `unmapped` ou `index past the table` aparecerem por draw, é o caso do uso guardado por desvio de S13.27 e
vale olhar); as recusas por motivo com a mensagem nova (esperado: só as sombras, pelo teto). FE na praça contra a âncora e o número de descritores amostrados (não deve mudar). **Custo por draw (hipótese a medir):**
por descritor, o programa, as leituras de cbuf, a raiz, `IsFullyMappedRange`, `DownloadMemory` do registro (2 µs medidos hoje para a tabela inteira, no Ocarina) e uma tabela de um elemento
refeita só quando o par muda; os três braços de 7.5-D2 passam a ser medíveis depois disto.
**Parei por:** fim da entrega.

### S13.30 Conferência do planejador sobre o relato S13.29 (2026-11-11; sobre `5449d98`)

Leitura do relato e da lista de commits; nenhum teste repetido (as contagens batem com a linha do `validation-log.md`; a
sonda do codador reproduz, por outro caminho, a do revisor em S13.27: 614 usos de registro único, 98 programas inteiros,
13 em parte, 41 nenhum).

- **Fiel a S13.28.** Cinco commits de um efeito, na ordem que impede um ponto do `git bisect` de emitir o descritor de um
  elemento antes de o pipeline entendê-lo. 108 mutações novas ou mantidas, todas por asserção, controles em zero.
- **Lacunas locais 1 a 3, que o codador pediu para confirmar (decisão do planejador):**
  1. **Índice sem valor definido** (deslocamento de 32 ou mais, campo de bits fora da palavra): view nula, contador
     `index_undefined`, log. **Confirmado:** é o mesmo critério dos outros casos do item 5 de S13.28.
  2. **Cbuf da raiz da tabela não ligado:** view nula, contado como não mapeado. **Confirmado**; melhor que o `ASSERT` do
     caminho de tabela.
  3. **Campo de exclusão fora do registro lança `RuntimeError`.** **Aceito por ora, com ressalva para o revisor:** é erro
     do programa, não do draw, e por isso deveria aparecer na tradução, não a cada draw. Se o revisor mostrar que pode
     acontecer com dado do jogo, passa a view nula como os outros.
- **Para o revisor olhar primeiro:** o item 3 acima; a hipótese do par (TIC 0, TSC 0) do caso nulo (lacuna 4, só o
  Windows confirma); o que a nuvem não alcança no pipeline (as chamadas reais de memória, os blocos fora dos bancos, a
  contagem); e a lacuna 7, preexistente: `JoinTextureInfo` não renumera o `descriptor_index` das instruções do vértice B.
- **Sobre a forma A (S13d):** o índice dela vem de um atributo de fragmento convertido de float (`ConvertF32S32` de
  `GetAttribute`), isto é, é por pixel de verdade; a leitura de S13.27 ("contador de laço") fica corrigida pelo que a
  sonda mostra no IR. Para ela, registro único não se aplica; a saída é tabela pequena ou outro mecanismo.

### S13.31 Parecer do diff sobre `1381605..9264b4a` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: S13c-B1, S13c-B2, S13c-B3, S13c-B4.
Base trazida do `dev`: `42b3a6b`. Peça nova, classe contrato; cinco commits de código, nenhum lote mecânico adicional.

- **[B] S13c-B1: o programa de índice lê outra palavra de cbuf quando o offset não está alinhado.**
  **Evidência (verificado e medido em sonda):** `buffer_texture.h`, `BuildIndexProgram` (linhas 339–362), guarda
  `offset + extra` sem o alinhamento da leitura original; `index_program.h`, `EvaluateIndexProgram`, repassa esse
  offset ao leitor, e `vk_graphics_pipeline.cpp:655` lê bytes nesse endereço. O caminho que calculava o índice no
  shader alinha: `emit_spirv_context_get_set.cpp:124–131`, `GetCbuf`, divide o offset pela largura do elemento.
  `GetCbufU32(CB0, 6)` e a mesma leitura com offset dinâmico 6 são aceitos por `UniformExpression` e pelo construtor:
  com bytes de cbuf `00 01 ... 1f`, o programa lê `0x09080706`, enquanto o shader lê `0x07060504` (offset 4).
  Também há a largura da leitura de 64 bits: `CompositeExtract(GetCbufU32x2(CB0, 4), 0)` lê offset 4 no programa,
  enquanto o backend com `support_descriptor_aliasing` alinha a 8 e lê offset 0. O frontend permite esses offsets
  (`frontend/ampere/ops_misc.cpp`, `Visitor::LDC`); não é IR impossível. A sonda nova reproduziu as três diferenças
  e um controle alinhado concordou. O teste dos três meios só usa palavras alinhadas e substitui as leituras por
  imediatos no dobrador, portanto não confere essa semântica de memória (`native_shader.cpp:9085–9089`).
  **Fecha quando:** os índices promovidos preservarem a palavra que a leitura original produz, para offsets
  imediatos e dinâmicos e para as duas palavras de 64 bits, com casos e mutações que peguem o desalinhamento.
  Uma leitura cuja equivalência não seja demonstrada pode continuar no caminho de tabela; não se exige outra
  implementação do interpretador nem se resolve uma divergência preexistente entre perfis do backend por suposição.
- **[B] S13c-B2: um resultado indefinido no braço não escolhido de `Select` elimina um índice válido.**
  **Evidência (verificado e medido em sonda):** `buffer_texture.h`, `BuildIndexProgram`, emite os três operandos
  antes de `IndexOp::Select`; `index_program.h:92–104,129–135` retorna `nullopt` assim que qualquer braço tem campo
  ou deslocamento indefinido. Para `Select(CB0[0] == 0, 7, 1 << CB0[4])`, com palavras 0 e 32, o construtor aceita
  oito nós, mas o avaliador devolve nada. O índice do shader é **7**: `EmitSelectU32`
  (`backend/spirv/emit_spirv_select.cpp:21`) emite `OpSelect`, que escolhe o primeiro valor; o resultado indefinido
  do outro operando não transforma esse valor escolhido em indefinido. O pipeline passa então a ligar a view nula
  em vez do registro 7. O teste existente cobre braço trocado e resultado indefinido da expressão inteira, não
  esta composição. **Fecha quando:** `Select` conservar o valor do braço escolhido quando só o outro é indefinido,
  em ambos os sentidos e com condições lidas de cbuf; resultado escolhido indefinido e programa malformado devem
  continuar recusados. Caso novo e mutação por asserção, ou recusa conservadora da promoção dessa expressão.
- **[B] S13c-B3: a junção de vértices expõe a seleção do descritor errado.**
  **Evidência (verificado e medido em sonda):** `texture_pass.cpp:1099–1110`, `JoinTextureInfo`, renumera
  `index_program`, mas descarta o índice devolvido por `descriptors.Add(joined)`. As instruções de B conservam
  `TextureInstInfo::descriptor_index`; `MergeDualVertexPrograms` concatena os blocos sem remapeá-lo
  (`frontend/maxwell/translate_program.cpp:431–460`; os dois passes de `dual_vertex_pass.cpp` só removem prólogo
  e epílogo). No caso mínimo, A e B usam a mesma raiz, tipo e campo, mas índices constantes **2** e **7**;
  ambos têm descritor local 0. Depois da junção existem os descritores 0 e 1, com os programas certos, mas a
  amostragem de B continua apontando ao 0 e recebe o registro **2**. O teste `Joining the texture info...`
  (`native_shader.cpp:9331`) só examina os vetores de `Info`, sem a instrução consumidora.
  **Relação com o diff:** a falta de remapeamento é preexistente, como S13.29 já diz, mas o diff a expõe neste
  caso: antes os dois usos da mesma tabela podiam compartilhar descritor e cada shader calculava seu índice;
  agora `index_program` participa da identidade e separa esses descritores. Portanto não é defeito independente
  que possa esperar outro item. **Fecha quando:** a junção preservar o recurso amostrado por A e B, inclusive
  quando insere, deduplica ou reordena os descritores de registro único; teste com a instrução consumidora e
  mutação que descarte o remapeamento. Se a correção ultrapassar os dois arquivos permitidos por S13.28 item 4,
  o planejador precisa fechar esse delta de alcance antes do pedido ao codador; este parecer não amplia o escopo.
- **[B] S13c-B4: cbuf de índice desligado pode substituir o dado por zero sem diagnóstico.**
  **Evidência (verificado por leitura):** `vk_graphics_pipeline.cpp:649–657` marca `unbound` e incrementa apenas
  um contador condicionado a `BackStats::Enabled()`. O aviso limitado de linhas 701–711 depende exclusivamente
  do resultado de `ResolveSingleRecord`. Se a palavra zero leva a um registro válido, o resultado é `Resolved`
  e não há aviso; com estatísticas desligadas não há contador nem log. Isso descumpre S13.28 item 5 (contador
  por caso e linha limitada também para cbuf desligado) e `AGENTS.md` 5.1. **Fecha quando:** a substituição por
  zero produzir o diagnóstico limitado próprio mesmo quando a resolução termina com sucesso e as estatísticas
  estão desligadas; conferir também o contador quando ligadas, sem mudar o valor zero nem interromper o draw.

- **[D] S13c-D6: a view nula ainda procura a TIC e a TSC 0 do jogo.** **Verificado em sonda e por leitura:**
  o par excluído `(0, 0)` de `single_record` passa por `CompactTextureTable::Build` e
  `CompactViewLookups`, gerando uma consulta à TIC 0; `add_compact_block` resolve a TSC 0 antes disso.
  `texture_cache.h`, `VisitImageView`, lê a entrada da tabela e pode criar/preparar uma imagem antes de a
  expansão aplicar `NULL_IMAGE_VIEW_ID`. Zero como índice do jogo não é o ID nulo do cache. **Hipótese:** TIC/TSC
  0 não usadas pelo shader podem conter lixo, ou uma imagem cara, e invalidar a garantia de continuar com view
  nula. Não demonstrei crash nem resultado amostrado errado nessa rota; por isso é [D]. **Alternativa:** levar os
  IDs nulos do host até o bind sem interpretar entradas arbitrárias do jogo, com caso que observe as consultas,
  ou demonstrar por que elas são seguras. A rodada do Ocarina só cobre o conteúdo da TIC/TSC 0 daquela partida.
- **[D] S13c-D7: raiz desligada é contada como índice fora da tabela.** **Verificado em sonda:**
  o pipeline deixa `base = size = 0`, e `ResolveSingleRecord` verifica `record + high > size` antes de testar
  `!base`; devolve `IndexOutsideTable`, não `RecordUnmapped`, ao contrário de S13.29 lacuna 2 e S13.30 item 2.
  A view continua nula. **Alternativa:** distinguir a raiz desligada antes do teste de tamanho ou corrigir o
  contrato/relato para essa classificação; não usar essa contagem como prova de acesso guardado por desvio.
- **[D] S13c-D8: falta a ressalva de memória no comentário da leitura de cbuf.** **Verificado por leitura:**
  S13.28 item 8 foi registrado no relato, mas o comentário novo de `single_record` não diz que só o registro de
  storage é baixado; as palavras do índice vêm da visão da CPU, sem download. **Alternativa:** explicitar ali
  essa limitação já aceita, para que uma futura investigação não confunda a disponibilidade do registro com
  a das palavras que o selecionam. Não se reabre o desenho nem se pede outro mecanismo de coerência aqui.
- **[D] S13c-D9: o histograma da sonda não é uma contagem completa de descritores de produção.**
  **Verificado por leitura:** `tools/native-texture-handle-probe/probe.cpp`, conjunto `descriptors`, usa só
  `(tipo, profundidade, programa)`, enquanto `Descriptors::Add` também distingue raiz, campo, passo e os demais
  componentes da identidade. Duas raízes diferentes com o mesmo programa de índice contam uma vez na sonda.
  As contagens de usos e de programas completos/parciais continuam conferíveis; o máximo de três descritores
  não prova sozinho um limite do pipeline. **Alternativa:** usar a identidade completa ou chamar esse número de
  agrupamento parcial, sem empregá-lo como prova dos limites agregados de descritores.
- **[D] S13c-D10: custo por draw e equivalência visual ainda sem medida.** **Verificado por leitura:**
  continuam por descritor a avaliação, as leituras de cbuf/raiz, a consulta de mapeamento, o download e a resolução
  de view/sampler, mesmo quando o par não muda. Os quatro pontos de entrada dos bancos de views/samplers pulam
  os blocos únicos; `compact_single` acompanha cada `push_back` e é limpo com `compact_blocks`; deque e descritor
  têm lifetime do pipeline. Não encontrei desvio dessa parte de S13.28. **Alternativa:** cumprir a rodada já
  devida em `handoff-planner.md` 3, com Ocarina andando e FE, FPS/tempo de quadro e draws por quadro contra as
  âncoras, além dos spans e contadores de S13.29. Ausência de tabela grande não demonstra custo nulo nem ganho
  visual; não há nova rodada exclusiva pedida neste parecer.
- **Fora do diff:** S13c-B3 foi conferido nos consumidores `MergeDualVertexPrograms` e `dual_vertex_pass.cpp`;
  é preexistente exposto pelo diff, portanto bloqueia esta entrega. S13c-D6 foi rastreado até o cache de texturas
  e a emissão dos descritores. Nenhum outro crítico independente aberto nesta revisão.

**Conferência do fechamento (verificado por leitura):** decisão por uso, orçamento de 64 nós, tamanho atual por
registro, teto de 16.384, identidade com `index_program`, logs de recusa com números e exclusão dos bancos seguem
S13.28, com os desvios acima. O campo de exclusão produzido por `Tracker::Exclusions` vem de `Track`/`MakeAddress`
(`buffer_texture.h:199–213,640–667`), que normaliza o campo e exige quatro bytes dentro do passo; o teste artificial
com offset 30/33 não mostra que dado do draw consiga criar esse campo. Não achei motivo para bloquear o throw
residual de `InvalidExclusion`; validá-lo na tradução tornaria a invariante mais clara. Forma A permanece S13d,
sem reabrir S13.28. A direção atende a prioridade do jogo e mantém o consumidor do cache existente; as falhas são
na equivalência do índice e na ligação/observabilidade, não uma exigência de arquitetura nova.

**Rodou:** duas sondas novas `-O2`, GCC 14.2.0, fora dos testes existentes. A primeira liga o construtor e o
avaliador reais, os emissores de IR e `JoinTextureInfo`: **6 verificações, 5 divergências esperadas para demonstrar
os defeitos, 1 controle alinhado concordante**, saída 0 do verificador da reprodução. A segunda chama `Build`,
`CompactViewLookups` e `ResolveSingleRecord` reais: **2 verificações**, a consulta ao par excluído zero e a
classificação da raiz zero. Logger descartado como no harness; nessa segunda sonda, `BackStats` desligado em stub.
Fontes temporárias não commitadas; nenhum código de produção ou teste foi alterado. Resumo reproduzível dos casos:

```text
bytes de CB0 = 00 01 ... 1f:
GetCbufU32(CB0, 6)                  esperado 0x07060504; obtido 0x09080706
GetCbufU32(CB0, GetCbufU32(CB1,0))   CB1[0]=6; mesma divergência
Extract(GetCbufU32x2(CB0,4),0)       perfil com aliasing: esperado 0x03020100; obtido 0x07060504
Select(CB0[0]==0,7,1<<CB0[4])        CB0[0]=0, CB0[4]=32: esperado 7; obtido undefined
GetCbufU32(CB0,4)                   controle: ambos 0x07060504
JoinTextureInfo(A: registro 2, B:7)  mesma raiz, descritores locais 0; B mantém 0 e escolhe 2
Build([(0,0)], excluded=[1])         1 lookup de imagem TIC=0, 1 índice de sampler TSC=0
ResolveSingleRecord(0, base=0,size=0) the index is past the table
```

**Não rodou:** nenhum harness, mutação, sanitizer, sonda do dump ou `msvc-check` já registrado na linha de
2026-11-11 para `1381605..9264b4a` foi repetido. As contagens do relato S13.29 e do registro conferem:
11 / 51.111 (índice), 9 / 87 (registro), 24 / 51.705 (formas), 1 / 493 (view), vizinhos 40 / 52.838;
mutações 17 + 50 + 16 + 25 = **108**, controles em zero. Não são cobertura dos casos novos acima.
Sem build integral de Vulkan, MSVC, jogo, imagem ou A/B na nuvem. A avaliação dos endereços e de `OpSelect`
usa a semântica conferida no backend, não uma execução SPIR-V nova; a sonda de junção não executa Vulkan.
`git diff --check` limpo. Retorno só do delta dos quatro [B] e do que a correção tocar.

### S13.32 Rodada do Windows do S13c: de 0,3 para ~15 FPS, com a imagem (planejador, 2026-11-11; build `42b3a6b`; partida `20261110-211430`)

**Medido, uma partida** (`docs/logs/2026-11-11-ocarina-s13c-42b3a6b/`; o usuário andou e girou a câmera na cabana inicial).

- **O S13c fez o que prometia:** `Single records (S13c)` resolve 3 a 12 mil registros por segundo, com **todos os casos de
  erro em zero** (índice indefinido, fora da tabela, não mapeado, handle fora dos limites, cbuf não ligado); a tabela de um
  elemento é reaproveitada em ~80% dos usos; spans `handles` 1,4% e `push images` 0,9% (eram 63,7% e 23,6%); zero
  `Payload overflow` (eram 2.422); a cena aparece ~10 a 15 s depois da carga do save (eram minutos).
- **FPS: 14,6 a 15,2** nas duas janelas medidas (0,3 antes). Não é o alvo (43 do Fritchii na mesma sala): a thread de
  trás continua no limite, agora pelo custo de oclusão, analisado em `gpu-contract-inventory.md` 7.5.45.
- **O que ainda é recusado:** 25 linhas `program refused`, 11 `Unresolved ... Phi`, e ~1,5 mil draws por segundo sem
  pipeline (5% dos draws): são a forma A (S13d, as sombras) e as recusas antigas (barreira `0x942`, ISBERD). Zero recusa
  por operação ou tipo.
- **Não medido:** a memória do processo (o usuário não informou nesta partida); o FE neste build; a imagem contra a de
  `fe5aea3` (sem captura nova).
- **Falta para o S13c:** fechar os quatro bloqueantes do parecer S13.31 (o diff foi revisado enquanto esta rodada era
  analisada). A medida do Windows está feita e vale para o código como está em `42b3a6b`.

### S13.33 Pedido: delta de S13c-B1 a B4 (planejador, 2026-11-11; sobre `441ee32`; classe contrato)

Os quatro bloqueantes de S13.31 são aceitos sem contestação. Nenhum foi visto no Ocarina (S13.32: todos os casos de erro
em zero, índices em palavras alinhadas), mas os quatro são diferença real entre o que o shader calculava e o que o
registro único calcula. **O codador lê S13.28, S13.31 e esta seção.** Um commit de código por bloqueante.

- **S13c-B1, a palavra de cbuf lida:** o programa de índice tem de ler **a mesma palavra** que a leitura original. Para
  `GetCbufU32`: offset imediato alinhado a 4 passa; offset dinâmico é alinhado para baixo a 4 no interpretador, como o
  backend faz (`emit_spirv_context_get_set.cpp`, `GetCbuf`: divide o offset pela largura do elemento). Offset imediato
  desalinhado: **não promove** (o uso fica no caminho de tabela). Para as duas palavras de `GetCbufU32x2`: só promove
  com offset imediato alinhado a 8; qualquer outro caso não promove (a leitura depende do perfil do backend e não vou
  resolver isso por suposição). Casos com os bytes `00 01 ... 1f` do parecer, para os dois sentidos, e mutações que
  tirem cada alinhamento.
- **S13c-B2, `Select` com braço indefinido:** o interpretador guarda, para cada valor da pilha, se ele é definido;
  `Select` devolve o braço **escolhido**, definido ou não, e ignora o outro. Só o resultado final indefinido devolve
  nada. Programa malformado continua recusado. Casos: braço não escolhido indefinido nos dois sentidos, com a condição
  lida de cbuf; braço escolhido indefinido; mutação que volte a propagar o indefinido do braço não escolhido.
- **S13c-B3, junção de vértice A com B (decisão de alcance do planejador):** remapear o `descriptor_index` das
  instruções de B pede mexer em `MergeDualVertexPrograms`, fora dos arquivos de S13.28. **Não se remapeia agora.**
  `JoinTextureInfo` passa a **recusar** (lançar, com mensagem própria e contada como as outras recusas de programa) a
  junção em que um descritor de registro único da origem não cai no mesmo índice que tinha no programa de origem.
  Fica correto e conservador: programa de dois vértices com handle de tabela é raro. O remapeamento geral (a lacuna
  preexistente de S13.29, item 7) vira item aberto. Caso com a instrução consumidora: A e B na mesma raiz com índices 2
  e 7 lança; a junção em que os índices coincidem passa. Mutação: a recusa removida.
- **S13c-B4, cbuf do índice desligado:** linha de log limitada (as mesmas 8 por caso) **sempre**, mesmo quando a
  resolução termina bem e com as estatísticas desligadas; o contador continua sob `BackStats::Enabled()`. O valor
  continua zero e o draw continua.
- **Deixas, decididas:** **D6 incorporada** se couber no lambda do pipeline: o caso nulo liga o id nulo do host
  direto, sem montar a tabela com o par (0, 0) e sem consultar a TIC e a TSC 0 do jogo; se pedir mudar
  `compact_texture_table.h`, pare nesse ponto e relate (o resto do delta segue). **D7 incorporada:** raiz desligada é
  testada antes do tamanho e contada como não mapeada, como S13.29 e S13.30 dizem. **D8 incorporada:** o comentário de
  `single_record` diz que só o registro é baixado e que as palavras do índice vêm da visão da CPU. **D9 incorporada:**
  a sonda conta descritores pela identidade completa. **D10:** é a rodada do Windows; a primeira está em S13.32.
- **Não muda:** o que já funciona na medida de S13.32; a forma A; o backend SPIR-V; `compact_texture_table.h`.
- **Verificação:** os harnesses e mutações de S13.29, a sonda do dump (as contagens de usos não devem mudar: os índices
  do Ocarina são palavras alinhadas), `msvc-check`. Relato como seção nova; volta ao revisor como delta.
- **Pare se:** a recusa da junção pegar um programa do dump do Ocarina (aí o remapeamento deixa de ser opcional: relate
  quantos); ou o alinhamento do offset dinâmico não for o que o backend faz nos dois perfis.

### S13.34 Relato: delta de S13c-B1 a B4 e deixas D6 a D9 (codador, 2026-11-11; `4c4180d..1958bed`)

Pedido: S13.33 sobre S13.28 e S13.31. Classe contrato, delta de revisão. Base do prompt `9983ab7`; rebase sobre `4c4180d` (só docs entraram no meio).
Sete commits, um por bloqueante e depois as deixas: `eded3f7` (B1), `4943fcb` (B2), `728092e` (B3), `15d56bd` (B4), `ceca885` (D7),
`2b1b5af` (D6 e D8, as duas no mesmo lambda), `1958bed` (D9). Não toquei a forma A, o backend SPIR-V, `compact_texture_table.h`, compute nem o OpenGL.

**O que mudou.**
- **S13c-B1** (`buffer_texture.h`, `BuildIndexProgram`; `index_program.h`, `IndexOp::CbufDynamic`). Conferido antes (verificado, `emit_spirv_context_get_set.cpp`,
  `GetCbuf`, `EmitGetCbufU32` e `GetCbufElement`): com aliasing o offset vira índice de `u32` (`offset / 4`, ou `>> 2` quando calculado); sem aliasing lê o
  `vec4` em `offset / 16` e o elemento `(offset / 4) % 4`. Os dois perfis caem na palavra `offset & ~3`, para offset imediato e calculado: **a condição de
  parada do alinhamento não valeu.** `GetCbufU32` com offset imediato múltiplo de 4 promove; imediato desalinhado **não promove**; offset calculado é alinhado
  para baixo a 4 no interpretador. As palavras de `GetCbufU32x2` só promovem com offset imediato múltiplo de 8; o resto (imediato a 4, calculado) não promove.
  O uso não promovido fica tabela.
- **S13c-B2** (`index_program.h`, `EvaluateIndexProgram`). Cada valor da pilha leva se é definido. `Select` devolve o braço escolhido como está e ignora o
  outro; condição indefinida dá indefinido. Toda outra operação com operando indefinido dá indefinido; `CbufDynamic` com offset indefinido dá indefinido
  **sem ler o buffer** (não conta como cbuf desligado). Só o resultado final indefinido devolve nada; programa malformado continua devolvendo nada.
- **S13c-B3** (`texture_pass.cpp`, `JoinTextureInfo`). O descritor de registro único da origem que `Descriptors::Add` devolve num número diferente do que
  tinha na origem **lança** `NotImplementedException` ("Buffer-backed texture one-record descriptor N of vertex B moves to M ..."), depois de uma linha
  `[BufferTexture] program refused: joining two vertex programs ...` (a mesma chave `program refused` das outras recusas, para a contagem por linha do log).
  O que mantém o número passa. Não há remapeamento.
- **S13c-B4** (`vk_graphics_pipeline.cpp`, lambda `single_record`; `buffer_texture_record.h`, `SingleRecordWarnings`). Cbuf do índice desligado: linha
  `... constant buffer CB<n> of the record index is not bound and reads zero; index <i>, <resultado>`, as primeiras 8, **qualquer que seja o resultado** e
  com as estatísticas desligadas; sai antes do `throw` de `InvalidExclusion`. O contador continua sob `BackStats::Enabled()`, o valor continua zero e o draw
  continua. A regra das linhas limitadas (por caso e a do cbuf desligado, com contagens separadas) saiu do lambda para `SingleRecordWarnings`, para ter teste.
- **D7** (`buffer_texture_record.h`, `ResolveSingleRecord`). `base == 0` é testado antes do tamanho e dá `RecordUnmapped`.
- **D6** (`buffer_texture_record.h`, `BindNullRecord`; `vk_graphics_pipeline.cpp`, `add_compact_block`). O registro que não é handle (todo resultado menos
  `Resolved`) liga `NULL_IMAGE_VIEW_ID` e `NULL_SAMPLER_ID` direto nos lugares do bloco e marca o bloco como sem consulta (`views_reused`): `CompactViewLookups`
  não gera consulta à TIC 0 e o sampler da TSC 0 não é resolvido. **Coube no pipeline, sem mudar `compact_texture_table.h`** (a condição de parada não valeu).
- **D8.** O comentário de `single_record` diz que só o registro é tornado disponível e que as palavras do índice (e a raiz) vêm da visão da CPU, sem download.
- **D9** (`tools/native-texture-handle-probe`). Os descritores de um programa são contados pela identidade de `Descriptors::Add` (tipo, profundidade, raiz, campo,
  passo, consulta de tamanho, programa); tamanho e contagem de uma tabela são palavras de cbuf que o dump não tem, e a saída diz isso.

**Lacunas locais decididas (peço que o revisor confirme as três primeiras).**
1. **D6, a tabela do caso nulo continua existindo.** S13.33 diz "sem montar a tabela com o par (0, 0)". O bloco precisa de uma tabela de um elemento
   (`PushCompactTextureBlock` e `CompactElementKey` leem o par e o `guest_index`), então a tabela do par excluído (0, 0) continua sendo montada, uma vez por
   descritor, só como forma; o que saiu foram as duas consultas. O D6 toca três pontos de `ConfigureImpl` fora do lambda: `add_compact_block` (não resolve o
   sampler e chama `BindNullRecord`), a chamada (`record.key.excluded` escolhe o tipo do bloco) e o laço que refaz as consultas quando a geração dos bancos muda
   (pula o bloco nulo, senão ele voltaria a consultar a TIC 0).
2. **D6, o sampler do caso nulo passa a ser o nulo do cache** (o sampler padrão do `TextureCache`, linear), não mais o da TSC 0 do jogo. Vale também para o
   registro excluído pela tag. **Hipótese:** indiferente para uma view nula; só a imagem no Windows confirma.
3. **B2, operações que não são `Select` não "curam" um indefinido** (`x & 0`, `x * 0`, `LAnd` com falso): ficam indefinidas, como no SPIR-V. Conservador: o
   pior efeito é a view nula num caso em que o shader teria valor por acaso.
4. **B3, a exceção é `NotImplementedException`**, a mesma das recusas do `TexturePass`: o `catch` de `vk_pipeline_cache.cpp` a registra com `LOG_ERROR` e o
   pipeline não é criado (draw sem pipeline, como as outras recusas).
5. **B4, a linha nomeia o primeiro cbuf desligado** lido pelo programa naquele draw; os contadores de linha são `static` dentro de `ConfigureImpl`, que é
   template: são 8 linhas por caso **por especialização** (cinco), como já era com o vetor que existia.
6. **Harness.** O caso do D6 monta uma `CompactTextureTable` real: o `ir_suite.sh` passou a compilar `common/cityhash.cpp`, e `log_stub.cpp` passou a definir
   `VideoCommon::BackStats::mode = 0` (estatísticas desligadas; o `back_thread_stats.cpp` não é construído lá). A linha do `ir_suite.sh` em `AGENTS.md` 6 diz que só o
   logger é stub: fica para o planejador acertar o texto.
7. **Testes mudados.** "Joining the texture info ... renumbers the index programs" teve os descritores da origem reordenados para manterem o número (senão a recusa
   nova o derruba) e o caso do programa inexistente passou a usar uma base vazia; a expressão "second word of a 64-bit read at a computed offset" saiu do teste dos
   três meios (agora é recusada, e está no caso novo do B1), por isso as asserções da etiqueta `[buffer-texture-forms]` caíram de 51.705 para 50.483.

**Achados fora do pedido (não corrigi; são do planejador).**
- **O espelho do B3 passa pela recusa (medido em sonda, não commitada).** A com índice uniforme (registro único) e B com índice que varia no draw (tabela), na
  mesma raiz: `JoinTextureInfo` não lança, ficam o descritor 0 (um elemento, de A) e o 1 (tabela de 100, de B), e o uso de B continua nomeando o 0, isto é,
  indexa com índice dinâmico um descritor de **um** elemento. Antes do S13c os dois eram a mesma tabela e dividiam o descritor 0, então o diff também expõe este
  caso. A regra de S13.33 fala só do descritor de registro único **da origem**. Uma linha o cobriria (recusar também o descritor de textura em buffer da origem que
  muda de número quando o número antigo, na base, é de registro único), mas é decisão de alcance e não a tomei. `texture_pass.cpp`, `JoinTextureInfo`.
- **Leitura de cbuf fora do tamanho ligado (verificado por leitura; preexistente no S13c, não é do delta).** `single_record` lê `cbufs[bank].address + offset`
  sem olhar o tamanho do buffer (`vk_graphics_pipeline.cpp`, `read_handle_word`); o shader, fora do tamanho, recebe o que o acesso robusto do host der (e zero
  acima de 0xFFFF elementos com `has_broken_robust`, só para offset calculado). É diferença entre o índice do programa e o do shader fora do alinhamento, que o B1
  não pedia.

**"Pare se" (conferido).** O alinhamento do offset calculado é o do backend nos dois perfis (acima). **A recusa da junção contra o dump: não dá para decidir pelo
dump.** A sonda mostra **25 programas de vértice com uso de tabela, os 25 com uso de registro único**, mas o dump nomeia cada programa pelo próprio hash e não
diz quais vértices são juntados (A com B), nem se o jogo usa vértice A. Esses 25 são o teto do que a recusa alcançaria; quantos ela pega de fato só o log do
Windows diz (a linha `program refused: joining two vertex programs`). Não parei por isso; se a linha aparecer, vale a condição de S13.33.

**Medido (eu, uma rodada cada, sobre `1958bed`).**
- `ir_suite.sh`: `[buffer-texture-index]` 15 casos / 49.889 asserções; `[buffer-texture-record]` 11 / 174; `[buffer-texture-forms]` 28 / 50.483;
  `[buffer-texture-view]` 1 / 493; as quatro etiquetas juntas 41 / 51.157; com os vizinhos de S13.29 **46 casos / 51.703**. Seis casos novos: dois do B1
  (os bytes `00 01 ... 1f` nos dois sentidos, e o uso desalinhado que fica tabela no `TexturePass`), um do B2, um do B3 (com o `descriptor_index` da instrução
  consumidora), um do B4 e um do D6 (contra `CompactViewLookups`, `ExpandViewLookups` e `PushCompactTextureBlock` reais); o do D7 ampliou um caso existente.
- Mutações, por asserção, controle 0: `index_program_mutants.py` **34 de 34** (eram 17; controle 0 de 15); `buffer_texture_mutants.py` **53 de 53** (eram 50; controle 0 de 28);
  `texture_pass_mutants.py` **19 de 19** (eram 16; controle 0 de 15); `buffer_texture_record_mutants.py` **39 de 39** (eram 25; controle 0 de 11);
  `buffer_texture_view_mutants.py` 9 de 9 (sem mudança; controle 0 de 1). Novas: 3 do alinhamento no construtor e 2 no interpretador (B1), 15 da definição por
  valor (B2), 3 da recusa da junção (B3), 8 das linhas limitadas (B4), 1 do D7 e 5 do D6. Uma mutação do B2 sobreviveu na primeira rodada por ser
  equivalente (o teste `!defined` do deslocamento era redundante): tirei o código redundante e a mutação passou a ser outra.
- **Sonda do dump** (868 programas, 152 com uso de tabela, 1.114 usos): **614 registro único, 500 tabela; programas 98 inteiros, 13 em parte, 41 nenhum**, como em
  S13.29: nenhum uso do Ocarina mudou de lado com o B1. Os 614 programas de índice continuam com 12 nós; os 500 continuam `ConvertF32S32 + GetAttribute +
  GetCbufF32`. Descritores por programa, agora pela identidade completa: 1 em 61, 2 em 28, 3 em 53, 4 em 10 (o maior é 4; era 3 pelo agrupamento parcial).
- `msvc-check` sobre `9983ab7`: 6 arquivos verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados; `--all-lines` em `vk_graphics_pipeline.cpp`,
  `buffer_texture_record.h` e `index_program.h`: 3 verificados, 0 achados. Precisou de `libx11-dev` e dos pacotes do ffmpeg (`AGENTS.md` 6); sem eles o
  pipeline dá "falha da ferramenta". A primeira forma do D6 (argumento padrão no lambda `add_compact_block`) derrubava o clang 18 na instanciação de
  `ConfigureImpl`; troquei por argumento explícito antes do commit.

**Não compilou na nuvem:** `vk_graphics_pipeline.cpp` (só a sintaxe pelo `msvc-check`). O que o harness não alcança: a fiação do lambda (a linha do cbuf desligado
e o `unbound_bank`; a escolha `NullRecordBlock`/`RecordBlock`; o `continue` do laço que refaz as consultas; o sampler não resolvido para o bloco nulo).
`tests.exe` compila os casos novos pela primeira vez no MSVC.

**Só o Windows confirma.** Build e `tests.exe` (`[buffer-texture-index]`, `[buffer-texture-record]`). Ocarina andando ~30 s, perfil `base`, contra S13.32: a linha
`Single records (S13c)` com os casos de erro em zero; **nenhuma** linha `program refused: joining two vertex programs` (se houver, contar: é a condição de parada de
S13.33) e nenhuma `is not bound and reads zero`; as recusas por motivo iguais às de S13.32 (um uso que deixasse de ser registro único por desalinhamento viraria
recusa pelo teto); a imagem igual, olhando o que tem registro excluído (o sampler nulo); FPS e trás por draw não piores que os 14,6 a 15,2 FPS.
**Custo esperado (hipótese, falta a medida no Ocarina, que é o jogo que passa pelo caminho):** por descritor de registro único e por draw, um `bool` por valor da pilha no
programa, dois testes das linhas limitadas, e, no caso nulo, duas consultas a menos (TIC 0 e TSC 0).
**Parei por:** fim da entrega.

### S13.35 Decisões sobre o relato S13.34 e complemento do delta (planejador, 2026-11-11; sobre `df0b80f`)

Conferido por leitura: `JoinTextureInfo` (`texture_pass.cpp`) recusa só quando o descritor **de registro único da origem**
muda de número, como S13.33 pedia. O relato aponta, com sonda, que isso não cobre o caso espelhado. Decisões:

- **Espelho do S13c-B3: entra no delta, como recusa (complemento pedido ao codador, um commit).** A regra passa a ser:
  a junção é recusada quando um descritor de textura em buffer da origem (registro único **ou** tabela) muda de número e
  **ele ou o descritor que fica no número antigo dele, na lista juntada, é de registro único**. Motivo: as instruções do
  vértice B guardam o número antigo; se ali fica um descritor de um elemento, um índice que varia no draw passa a
  indexá-lo. É a mesma diferença de valor do B3, exposta pelo mesmo diff, e por isso é [B] da peça e não item à parte.
  Mesma linha `program refused: joining two vertex programs` e mesma exceção. Teste: A com índice uniforme e B com
  índice variável na mesma raiz lança; os dois com tabela (sem registro único) continuam passando; mutação que tire a
  metade nova da condição. Tabela contra tabela que muda de número continua sendo a lacuna preexistente de S13.29,
  item 7 (`handoff-planner.md` 5), fora deste delta.
- **Condição de parada do B3 pelo dump: aceito que o dump não responde.** Passa para a rodada do Windows: contagem de
  `program refused: joining two vertex programs` no Ocarina. Diferente de zero torna o remapeamento obrigatório antes
  de o S13c ser dado por validado.
- **Leitura de cbuf do índice além do tamanho ligado: entra no mesmo complemento, outro commit.** `read_handle_word`
  (`vk_graphics_pipeline.cpp`, lambda `single_record`) lê a palavra sem olhar o tamanho do buffer ligado, e o shader
  receberia o que o acesso robusto do host dá. Palavra fora do tamanho ligado lê **zero**, com a mesma linha limitada e
  o mesmo contador do cbuf desligado (S13c-B4), dizendo "past the bound size". Grau do efeito: deduzido, sem ocorrência
  (a linha do S13c em S13.32 tem tudo em zero); entra porque é o mesmo lambda e uma comparação.
- **Lacunas locais 1 a 7 do relato: aceitas.** D6 com a tabela de forma (o que importava eram as consultas à TIC e à TSC
  0); sampler nulo do cache no caso nulo, **hipótese** a conferir na imagem do Windows; operações que não curam
  indefinido (conservador); o resto como relatado. O revisor confere as três primeiras, como o codador pediu.
- **`AGENTS.md` 6:** a linha do `ir_suite.sh` passa a dizer o que o stub define (acertado neste commit).
- **Para a revisão do diff (delta de S13c-B1 a B4):** começa depois do complemento; alcance `4c4180d..` o commit do
  complemento, só os arquivos do S13c (os commits do passo 3 de 7.5-D2 estão intercalados e têm revisão própria).

### S13.36 Relato: complemento do delta do S13c, o espelho do B3 e a palavra de cbuf além do tamanho ligado (codador, 2026-11-11; `14991c4..bb16eaa`)

Pedido: S13.35, com S13.33 e S13.34. Classe contrato, complemento de delta, alcance fechado. Dois commits: `d1e425e` (a recusa espelhada) e `bb16eaa` (a palavra
além do tamanho ligado). Este relato foi escrito depois do parecer S13.37 e é o que o S13c-B5 pede: as rodadas abaixo terminaram depois do push dos dois commits,
e nenhum código mudou depois de `bb16eaa`.

**O que mudou.**
- **Espelho do S13c-B3** (`texture_pass.cpp`, `JoinTextureInfo`). O descritor de textura em buffer da origem que muda de número é recusado também quando o
  descritor que tem o número antigo dele é de registro único: mesma linha `[BufferTexture] program refused: joining two vertex programs ...` e mesma
  `NotImplementedException` ("Buffer-backed texture descriptor N of vertex B moves to M ... and a one-record descriptor has its number"). A recusa do registro
  único da origem que muda de número (S13.34) fica como estava. Tabela cujo número antigo fica com outra tabela continua passando (lacuna de S13.29, item 7).
- **Palavra de cbuf do índice além do tamanho ligado** (`buffer_texture_record.h`, `ClassifyIndexWord`; `vk_graphics_pipeline.cpp`, lambda `single_record`).
  A palavra que termina depois de `ConstBufferInfo::size` lê **zero** e não é lida da memória do jogo. Usa o contador `single_record_cbuf_unbound` e a linha
  limitada do B4, que agora diz qual dos dois foi: `constant buffer CB<n> of the record index is not bound and reads zero` ou `... is read past the bound size
  and reads zero`. As duas causas dividem as 8 linhas.

**Lacunas locais decididas.**
1. **O número antigo é olhado na base no momento do `Add`,** não na lista final (verificado por leitura): um descritor da origem que entra depois cai além desse
   número, ou muda de número e é recusado por si. Dá o mesmo resultado que olhar a lista juntada, sem segunda passada.
2. **Só descritor em buffer da origem,** como S13.35 escreve: uma textura comum da origem que muda de número e deixa o número a um registro único **passa**, e o
   caso de teste fixa isso como a lacuna antiga. É o mesmo efeito (o uso de B amostraria o descritor de A); tirar a condição é uma palavra, mas é alcance.
3. **A raiz da tabela não ganhou o teste de tamanho:** S13.35 fala da palavra do índice. `single_record` continua lendo o ponteiro e o tamanho da tabela em
   `cbuf_offset` e `cbuf_offset + 8` sem olhar o tamanho ligado do cbuf da raiz.
4. **A conta do tamanho é em 64 bits** (`offset + 4 > size`): offset perto de 2^32 não dá a volta. Buffer ligado com tamanho 0 lê zero em qualquer offset.

**Medido (eu, uma rodada cada, sobre `bb16eaa`).**
- `ir_suite.sh`: `[buffer-texture-index]` 16 casos / 49.912 asserções; `[buffer-texture-record]` 12 / 191; `[buffer-texture-forms]` 29 / 50.506;
  `[buffer-texture-view]` 1 / 493; as quatro etiquetas juntas **43 casos / 51.197**. Dois casos novos: o da junção espelhada (A uniforme e B variável na mesma
  raiz, pelos programas, lança; os dois com tabela passam; e os lugares, à mão) e o da palavra além do tamanho.
- Mutações, por asserção, controle 0: `texture_pass_mutants.py` **23 de 23** (eram 19; controle 0 de 16), com as 4 novas (a metade nova tirada, qualquer tabela
  que muda recusada, sem a condição de buffer, sem a condição de mudar de número); `buffer_texture_record_mutants.py` **45 de 45** (eram 39; controle 0 de 12),
  com as 6 novas (tamanho ignorado, só o primeiro byte, um a mais, soma em 32 bits, buffer desligado lido pelo tamanho, nome trocado na linha).
- `msvc-check` sobre `14991c4`: 4 arquivos verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados (inclui `vk_graphics_pipeline.cpp`).
- Não repeti: `index_program_mutants.py`, `buffer_texture_mutants.py`, `buffer_texture_view_mutants.py` e a sonda do dump (o código que cobrem não mudou desde S13.34).

**Não compilou na nuvem:** `vk_graphics_pipeline.cpp` (só a sintaxe). Sem teste: a fiação do lambda (o `ClassifyIndexWord` chamado com `cbufs[bank].size`, a
causa guardada do primeiro cbuf e o nome na linha).

**Só o Windows confirma.** Além de S13.34: no Ocarina, a linha `Single records (S13c)` com `cbuf unbound` em zero e nenhuma linha `is read past the bound size`.
**Se aparecer, importa:** quer dizer que o jogo liga um cbuf do índice com tamanho menor que o offset lido, e os registros passam a ser o de índice zero onde
antes eram o da memória do jogo (hipótese de risco: o tamanho ligado é o registrador do jogo, e em S13.32 ele não era olhado). A contagem de
`program refused: joining two vertex programs` continua sendo a condição de S13.35.
**Custo esperado (hipótese, falta a medida no Ocarina):** uma comparação por palavra de cbuf lida pelo programa de índice, por descritor de registro único e por draw.
**Parei por:** fim da entrega.

### S13.37 Parecer do delta de S13c-B1 a B4 sobre `bb16eaa` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] aberto: **S13c-B5 (verificação do complemento)**. O código atende aos critérios de
B1 a B4, inclusive à recusa espelhada de S13.35; falta evidência de validação dos dois commits finais para encerrar
esta entrega. Alcance: só os nove commits S13c em `4c4180d..bb16eaa`; os cinco **Occlusion packets** têm parecer
em `gpu-contract-inventory.md` 7.5.50. Base inicial do pedido: `14991c4`, avançada até o complemento `bb16eaa`.

**B1 a B4 (verificado por leitura do código, casos e mutações):**
- **B1:** `BuildIndexProgram` promove U32 imediato só alinhado a 4; U32 calculado chega ao avaliador, que alinha
  para baixo a 4. U64 só promove com offset imediato alinhado a 8, nas duas palavras; os demais ficam tabela.
  Isso evita escolher por suposição entre os perfis de `GetCbuf` do backend. Os casos com bytes `00 01 ... 1f`
  e de não promoção cobrem ambas as palavras e offsets calculados. O complemento usa `ClassifyIndexWord` antes
  da leitura física: `offset + 4` em 64 bits tem de caber no tamanho ligado; fora dele devolve zero, registra a
  origem `PastBoundSize` e segue o diagnóstico de B4. O alinhamento acontece antes dessa classificação.
- **B2:** a pilha guarda valor e definição; `Select` conserva só o braço escolhido, e condição indefinida não
  escolhe. Deslocamento/campo inválido produz valor indefinido na pilha em vez de abandonar toda a avaliação.
  Offset calculado indefinido não lê cbuf. Erros de formato continuam em `failed`, portanto nem um `Select`
  de braço válido aceita underflow, operandos faltantes, opcode desconhecido ou valor extra. O caso novo cobre
  ambos os sentidos do select, braço escolhido inválido, condições e operações compostas.
- **B3, nos dois sentidos:** `JoinTextureInfo` obtém `joined_index` e recusa o registro único da origem que muda
  de número; o complemento também recusa a tabela em buffer da origem que muda de número e deixa o número
  antigo ocupado por um registro único da lista juntada. Há log `program refused: joining two vertex programs`
  e `NotImplementedException`, recebida pelo caminho de recusa do pipeline. Os testes usam o `descriptor_index`
  da instrução consumidora, além dos vetores, e incluem preservação do índice, deduplicação, base vazia e o
  espelho A uniforme/B variável. Tabela/tabela e textura comum continuam com a lacuna preexistente explicitamente
  separada em S13.35; este delta não é remapeamento geral. Se um descritor ainda fosse acrescentado depois ao
  número antigo de uma tabela já examinada, um registro único nesse número também teria mudado de seu próprio
  número na origem e seria recusado por sua vez. Não encontrei escape da regra fechada para descritores em buffer.
- **B4:** `unbound` independe do resultado da resolução; `TakeCbufUnbound` tem limite próprio de oito e é chamado
  antes da seleção de outcomes, fora de `BackStats::Enabled()`. Assim o aviso sai inclusive com registro resolvido
  e estatísticas desligadas; o contador continua condicionado e o valor substituído continua zero. Fora do tamanho
  ligado compartilha o limite/contador, mas a mensagem identifica a causa e o primeiro banco afetado. Limite por
  especialização e nomear só o primeiro banco são as lacunas locais aceitas, não uma promessa de oito por sessão.

**Três lacunas locais e D6 a D9 (verificado por leitura):**
- **Tabela de forma do D6 aceita:** o par excluído `(0,0)` continua dando forma ao bloco, sem interpretar TIC/TSC
  zero do jogo. `BindNullRecord` preenche IDs nulos do host e marca `views_reused`. O pipeline pula a resolução
  de sampler do bloco nulo, mantém os blocos únicos fora dos bancos e conserva a marca nula na segunda rodada
  de resolução por mudança de geração. `CompactViewLookups` não lista a TIC desse bloco; expansão e emissão
  usam os IDs nulos. O caso testa os helpers reais e os vizinhos do bloco, não o `ConfigureImpl` inteiro.
- **Sampler nulo do cache aceito:** `TextureCache` reserva `NULL_SAMPLER_ID` ao construir o sampler padrão;
  não é um `VkSampler` inexistente nem consulta da TSC 0. `PushImageDescriptors` aplica a seleção tipada e
  `Sampler::HandleFor` sobre os recursos nulos do cache. A ausência de mudança visual permanece hipótese para
  a rodada já pedida no Windows, inclusive para registro excluído por tag; não foi demonstrada nesta sessão.
- **Indefinido que não se cura aceito nos termos de S13.35:** operações fora de `Select` mantêm o estado
  indefinido; só o select com condição definida ignora o outro braço. Não há novo valor inventado por `x & 0`
  ou `x * 0`. O resultado final indefinido segue view nula, contador e aviso. É a decisão conservadora aceita.
- **D7/D8:** raiz nula é classificada antes de tamanho como `RecordUnmapped`; o comentário do leitor distingue
  download do registro de storage e palavras de cbuf/raiz na visão da CPU, sem download.
- **D9:** a sonda agora distingue raiz, campo, passo, consulta, tipo/profundidade e programa de índice. A ausência
  de tamanho/contagem de tabela no dump está declarada. As contagens de usos não mudaram no relato; o histograma
  passa a até quatro descritores. Os 25 programas de vértice com registro único são candidatos, não prova de
  quais pares A/B o jogo usa. A condição de parada passou expressamente para a contagem de recusas no Windows.

- **[B] S13c-B5: falta o relato rastreável da verificação do complemento `d1e425e`/`bb16eaa`.**
  **Evidência (verificado):** no `dev` remoto disponível até `bb16eaa`, o documento termina em S13.35; **S13.36
  não existe**. A última linha de validação do S13c e S13.34 alcançam só `1958bed`, antes do espelho da junção e
  da leitura fora do tamanho ligado. O complemento acrescenta dois casos e mutações novas: o relato anterior
  não demonstra sua execução nem a falha das mutações exigida por `AGENTS.md` 2/5.3. A busca foi feita no `dev`
  atualizado e no histórico, não se presumiu que a seção estivesse ausente só da base antiga do pedido.
  **Fecha quando:** publicar S13.36 e sua linha de validação, identificando o complemento e os resultados dos
  casos, mutações/controles e sintaxe do adaptador que ele toca; ou fornecer evidência equivalente já existente
  para conferência. Não se pede repetir o que já tiver sido executado: a falta aqui é de evidência acessível.
  Retorno só desse ponto e de eventual código alterado depois de `bb16eaa`, sem nova revisão do delta inteiro.
- **[D] novas:** nenhuma. As decisões D6 a D9 estão fiéis; a imagem, o custo do avaliador por draw e a recusa no
  Ocarina continuam na validação Windows já prevista, não são aceites dados por uma leitura de código.
- **Fora do delta:** nenhum novo crítico independente. As lacunas de junção que S13.35 deixou à parte não foram
  reabertas; o passo 3 de oclusão foi examinado em seu próprio parecer.

**Rodou:** só leitura; conferência das contagens de S13.34 com a linha de `validation-log.md`: índice
**15 casos / 49.889 asserções**, registro **11 / 174**, formas **28 / 50.483**, view **1 / 493**, vizinhos
**46 / 51.703**; mutações **34 + 53 + 19 + 39 + 9**, controles em zero; sonda 614/500 usos, programas 98/13/41,
`msvc-check` 6 arquivos e três com `--all-lines`, zero achados. São resultados relatados pelo codador, não meus.
Leitura das listas finais do complemento (23 mutações de `TexturePass`, 45 de registro) não conta como execução.
`git diff --check` nos documentos. **Não rodou:** nenhum harness, mutação, sonda de dump, sanitizer ou
`msvc-check` repetido; sem build Vulkan integral, MSVC, `tests.exe`, jogo, imagem ou A/B na nuvem. Não há resultado
atribuído a S13.36 ausente nem uma execução nova inventada para preencher essa falta.

### S13.38 Parecer do delta de S13c-B5 sobre `a4e5610` (revisor, 2026-11-11)

**Veredito:** aprovado. [B] abertos: nenhum. **S13c-B5 fechado** pela publicação de S13.36 e da linha de validação
em `f2c2daf`. O delta do S13c fica aprovado; B1 a B4 e as decisões já conferidas em S13.37 não foram reabertos.

**Evidência conferida (verificado por leitura):** S13.36 identifica `d1e425e`/`bb16eaa` e as rodadas feitas sobre
`bb16eaa`: índice **16 casos / 49.912 asserções**, registro **12 / 191**, formas **29 / 50.506**, view **1 / 493**,
etiquetas juntas **43 / 51.197**. O espelho da junção acrescenta um caso e quatro mutações de `TexturePass`:
**23 de 23**, controle **0 de 16**. O limite da palavra de cbuf acrescenta um caso e seis mutações de registro:
**45 de 45**, controle **0 de 12**. As listas e os casos conferem com o diff já lido; os resultados batem com o
`validation-log.md`. `msvc-check` sobre `14991c4`: **4 verificados, 0 achados**, incluindo o adaptador Vulkan.
Não houve mudança em `src/` ou `tools/` entre `bb16eaa` e a base deste parecer. A evidência agora cobre o
complemento, sem atribuir a ele a execução anterior de S13.34. Nenhum [B] ou [D] novo; fora do delta: nada.

**Rodou:** só leitura de S13.36, critério de B5 em S13.37, registro e listas de casos/mutações;
`git diff --check`. **Não rodou:** nenhum teste, mutação, sanitizer, sonda ou `msvc-check` repetido; sem build,
jogo, imagem ou A/B novo. A rodada posterior do usuário em `gpu-contract-inventory.md` 7.5.52 não foi
reanalisada aqui. As pendências de validação permanecem em `handoff-planner.md` 3; não se declara marco vencido.

### S13.39 Rascunho de desenho do S13d: a forma A cai na tabela que já existe, com contagem pelos registros que cabem e índice limitado (planejador, 2026-11-11; sobre `e0f8b6f`; classe contrato; espera o revisor)

Classe contrato: muda o que o tradutor aceita e o código gerado de todo programa com tabela de textura em buffer (o FE
usa esse caminho).

**1. Problema verificado**

- **Imagem (usuário, 2026-11-11, duas capturas da mesma cabana):** no Fritchii v5.7 há sombras e relevo nos materiais;
  no `dev` `e96dfaa` a cena sai chapada, sem sombras.
- **Medido (partidas `192139` e `200155`, `perf-ledger.md` 2, "P-3 refinado"):** 46 a 57 draws por quadro são
  descartados por falta de pipeline; cada partida tem 43 a 51 erros de `CreateGraphicsPipeline`, e **40 de 51** são
  `Buffer-backed texture array bounds or descriptor limits: table size 98368 bytes, stride 96, 1024 elements (the size
  is not a multiple of the stride); the record index is not the same for the whole draw`. Cada tentativa é traduzida na
  thread de trás, não entra no cache e se repete por estado e por partida: 5 dos 8 quadros acima de 70 ms andando.
- **O que é a forma A (S13.27, S13.29):** 500 usos em 54 programas do dump, todos `SampleDrefImplicitLod` de `Color2D`
  com profundidade (sombras). O índice do registro é por pixel e por iteração (`ConvertF32S32` de `GetAttribute`, lista
  lida em laço): não existe um registro único por draw. Raiz `cb0+1312`, passo 96, a mesma raiz dos usos de passo 32.
  O tamanho 98.368 é múltiplo de 32 (3.074 registros de passo 32) e não de 96: o buffer é um só, lido com dois passos.
- **Verificado no código (`shader_recompiler/ir_opt/texture_pass.cpp`, no ramo de tabela depois do registro único do
  S13c):** a recusa é `size % source->stride`; passado esse teste, o uso vira tabela (`addr.dynamic_offset =
  source->index`, `addr.count = elements`), com o teto `HostTranslateInfo::max_buffer_texture_elements` (16.384) e os
  limites do dispositivo. É o caminho que o FE usa com ~2,4 mil registros; `texture_cache/compact_texture_table.h`
  reduz a tabela aos pares distintos de textura e sampler.
- **Verificado no código, defeito à parte que este item precisa fechar:** no mesmo arquivo, onde o índice do descritor é
  posto na instrução (`inst->SetArg(0, cbuf.buffer_source.enabled ? IR::Value{cbuf.dynamic_offset} : UMin(...,
  count - 1))`), a tabela em buffer recebe o índice **sem limite**; o caminho clássico é limitado por `UMin`. O backend
  (`backend/spirv/emit_spirv_image.cpp`, `Texture`) faz `OpAccessChain` com esse índice. Índice maior ou igual a
  `count` é acesso fora do array de descritores: comportamento indefinido no Vulkan (`AGENTS.md` 5.2). Preexistente,
  deduzido, sem ocorrência medida; na forma A o índice vem de dado por pixel, então deixa de ser teórico.
- **Verificado no código (`texture_cache/buffer_texture_record.h`, `ResolveBufferTextureRecord`):** no registro único, o
  registro cujas palavras lidas passam do tamanho atual da tabela vira view nula (`IndexOutsideTable`), e handle fora
  da tabela de TIC ou TSC também. A regra é `registro × passo + fim_das_palavras <= tamanho`.
- **Referência (lida pelo planejador, Fritchii tag `fritchii-v5.8.4`, `shader_recompiler/ir_opt/texture_pass.cpp`):**
  quando o programa do handle não pode ser montado para o draw inteiro ("a handle that changes in a loop"), o fork
  cai na busca antiga pelos loads, "which at least gives the shader a texture": **uma textura fixa para todas as
  iterações**. As sombras de lá são uma aproximação. Aqui a tabela com índice dinâmico já existe e é exata.

**2. Mecanismo (dois commits, nesta ordem)**

1. **Limitar o índice da tabela em buffer.** No ponto citado acima, com `count > 1` e `buffer_source.enabled`, o
   argumento passa a ser `UMin(dynamic_offset, count - 1)`, como no caminho clássico (sem o deslocamento, que é do
   clássico). Vale para toda tabela em buffer, inclusive as do FE. Commit próprio porque muda o código gerado de jogo que
   já roda: mede-se sozinho.
2. **Contar os registros que cabem, em vez de exigir tamanho múltiplo do passo.** A contagem de elementos de uma tabela
   de índice não uniforme passa a ser o número de registros cujas palavras lidas ficam inteiras dentro do buffer, pela
   mesma regra do registro único:
   `fim = maior fim de palavra lida no registro` (o handle, `source->offset + 4`, e os campos de exclusão);
   `elementos = tamanho >= fim ? (tamanho - fim) / passo + 1 : 0`.
   Sai a recusa "the size is not a multiple of the stride"; entra "no whole record fits" quando `elementos == 0`.
   Ficam como estão: tamanho zero, tamanho acima de 32 bits, passo zero, o teto de 16.384 e os três limites do
   dispositivo, agora comparados com a contagem nova. A mensagem de recusa continua com os números.
3. **Sal do tradutor:** se o código gerado de programas já guardados muda (item 1), `Shader::Ampere::
   NATIVE_TRANSLATOR_SALT` sobe, para o cache em disco não devolver pipeline antigo. O codador confere a regra de quando
   subir e diz no relato.
4. **Log:** a linha `[BufferTexture]` do início (`vk_pipeline_cache.cpp`) passa a dizer a regra nova da contagem.

**3. O que não muda.** O registro único do S13c e os seus programas de índice; o teto de 16.384; compute e OpenGL (a
recusa de S13b fica); o formato do cache em disco; `compact_texture_table.h`; a regra de exclusão por campo.

**4. O que muda para o jogador.** Esperado (hipótese até a rodada): as sombras do Ocarina aparecem; os 40 erros por
partida somem e, com eles, as traduções repetidas, porque o pipeline que passa a existir é gravado no cache. No FE,
nada visível: o limite do índice só age em índice fora da tabela.

**5. Riscos, e onde cada um é tratado**

| Risco | Tratamento |
| --- | --- |
| Registros além do vetor real do jogo (o buffer é compartilhado com outro passo) decodificam bytes que não são handle | o caminho de tabela tem de dar view nula para TIC ou TSC fora da tabela, como o registro único faz; **o codador confere antes de codar** (item 1 de "Pare se") |
| Custo: tabela de até 1.024 elementos nos draws de sombra | medir (seção 7); a tabela compacta e o reaproveitamento entre draws existem; se passar do orçamento, entra a reserva da seção 8 |
| O limite do índice esconde índice inválido do jogo | declarado; é o que o caminho clássico já faz; a alternativa (elemento nulo extra) está na pergunta 2 |
| Amostragem com profundidade na tabela precisa de `nullDescriptor` | regra do S13b, já no código: sem ele o programa é recusado com mensagem |

**6. Testes (nuvem: `sh tools/native-shader-harness/ir_suite.sh '[buffer-texture-index]'`, casos de
`src/tests/video_core/native_shader.cpp`)**

- o caso que hoje espera "not a multiple of the stride" (`32 * 10 + 4`) passa a ser tabela de 10 elementos;
- cabeçalho e sobra: tamanho `fim + k × passo + r` com `0 <= r < passo` dá `k + 1`; tamanho menor que `fim` dá a
  recusa "no whole record fits"; campo de exclusão depois do handle entra no `fim`;
- o teto e os limites do dispositivo contam pela contagem nova (um caso no limite, um acima);
- o IR da tabela em buffer tem `UMin` com `count - 1` no índice; o registro único não tem; o clássico continua igual;
- o caso do Ocarina: tamanho 98.368, passo 96, deslocamento do dump: tabela aceita, com a contagem dita no relato.
- **Mutações, cada uma derrubando caso por asserção:** contagem com um a mais e com um a menos; ignorar o deslocamento
  do handle; ignorar o campo de exclusão; sem o `UMin`; `UMin` com `count` em vez de `count - 1`.
- Sonda `tools/native-texture-handle-probe` no dump do Ocarina: quantos dos 54 programas passam a traduzir, e os que
  ficam, com o motivo.

**7. Medidas (Windows, um build; o braço antigo é o pai no commit anterior a este item)**

- **Ocarina na cabana, `Bc3`, `GPU Clocks` em `Normal`, 15 s parado e 2 a 3 min andando, duas partidas seguidas:**
  a imagem contra a captura do Fritchii (sombras do Link, das plantas e dos objetos); erros de `CreateGraphicsPipeline`
  por partida (de 43–51 para ~11) e draws sem pipeline por quadro (de ~50 para os das outras recusas);
  `Total Pipeline Count` maior na segunda partida; quadros acima de 70 ms andando na segunda partida; custo: trás por
  quadro, spans `handles`, `push images` e `resolve`, linha `Back thread tables and ranges` (construções de tabela
  compacta, elementos, "% changed"); quedas por minuto, `1% low` e média contra 7.10.32.
- **FE na praça:** imagem igual; quadro contra a âncora (o limite do índice é o único efeito lá).
- **O que derrubaria:** sombra errada ou textura trocada num jogo de referência; queda do driver; custo acima de 5% no
  quadro do Ocarina andando ou do FE.

**8. Reserva, só se o custo passar do orçamento.** A saída do fork: uma textura fixa para todas as iterações do laço.
É mitigação declarada (`AGENTS.md` 4.1): relaxa dado lido pelo shader (todas as luzes amostram a mesma sombra), entra
como política L4 com o exato selecionável, com contador de usos. Não desenhar antes da medida.

**9. Pare se (codador):** (1) o caminho que resolve os elementos da tabela no draw não der view nula para handle com
TIC ou TSC fora das tabelas, ou ler além do tamanho atual do buffer; (2) o `UMin` já existir em outro ponto do backend
para a tabela em buffer (aí o item 1 é só teste); (3) a contagem nova mudar o número de elementos de alguma tabela do
FE (o dump e os testes dizem); (4) subir o sal exigir mudança de formato do cache.

**10. Perguntas ao revisor**

1. A contagem pelos registros que cabem é contrato suficiente, dado que o tamanho real do vetor de passo 96 não é
   conhecido, ou algum caminho precisa do tamanho exato?
2. Índice fora da tabela: `UMin(count - 1)` (igual ao clássico) ou um elemento nulo a mais no fim do array, para o
   acesso inválido ler zero em vez do último registro?
3. O limite do índice num commit separado, medido no FE, cobre o risco de mudar código gerado de jogo que roda?

**11. Fora deste passo (pré-desenhos para quem continuar)**

- **"Unresolved buffer-backed texture expression Phi after 0 references" (11 dos 51 erros):** handle escolhido por
  `Phi` que o `Tracker` não recupera. Primeiro passo: `tools/native-texture-handle-probe` no dump do Ocarina
  (`docs/dumps/README.md`) para achar os programas e a forma do `Phi`; depois comparar com as três formas de S13.3
  (`ir_opt/buffer_texture.h`). Sem a forma identificada, não desenhar.
- **Recusas de ISBERD de geometria e a barreira `0x942`** (48 linhas `Native graphics shader rejected ... ISBERD mode`
  por partida): itens abertos de S12 e de `ocarina-plan.md` O0.16, "pedem desenho próprio". Ordenar pelo que falta na
  imagem depois da rodada deste item: se as sombras aparecerem e o relevo continuar chapado, são os próximos.
- **P-3a (lembrar a recusa, `ocarina-walk-design.md` 3):** perde peso se este item tirar 40 das 51 recusas; decidir
  com D2.

### S13.40 Parecer do desenho S13d sobre `7fcabc4b` (revisor, 2026-11-11)

**Veredito: bloqueado por S13d-B1.** Alcance: S13.39, com S13.27/29 como contexto. Uma rodada completa do
rascunho; o porte de P-1/D1/D3 e os pré-desenhos do item 11 não são esta revisão.

**Prioridade e encaixe:** aceitar a forma A ataca imagem ausente e traduções repetidas medidas. Contagem e índice
pertencem a `TexturePass`, que já prova a origem e cria o descritor. Reusar a tabela compacta e os consumidores de
binding existentes é adequado; não exige subsistema paralelo. Não é execução de command list nem mudança de
argumento indireto: o dado alterado é a escolha de recurso pelo shader. Exatidão só é demonstrável para acessos
cujos campos estão no buffer e cujos índices/handles são válidos.

- **[B] S13d-B1 — a condição 1 de “Pare se” já está satisfeita no código atual.**
  `GraphicsPipeline::ConfigureImpl`, lambda `read_handle` (`vk_graphics_pipeline.cpp`, linhas 554–560 neste commit),
  lança `RuntimeError` quando TIC ou TSC passam do limite. `buffer_handles` chama `read_handle` para **todos** os
  elementos antes de conferir `source.exclusions` (linhas 614–633). Portanto, um registro que o shader nem usa, ou
  que está excluído pelo tag, pode descartar o draw; não vira view nula. O plano conta todos os registros cujos campos
  cabem no buffer compartilhado, incluindo bytes de outros usos, e depende precisamente dessa proteção. O registro
  único tem classificação nula, mas ela não é usada no ramo de tabela. Isso é leitura de caminho explícito, não
  hipótese de que algum TIC do dump seja inválido.
  **Fecha quando:** o fechamento define a resolução de elemento inválido/excluído no binding da tabela, preserva os
  outros elementos e diz o diagnóstico e como o nulo chega ao payload/compactação. Acrescentar caso de tabela com
  registro válido, handle fora do TIC/TSC e registro excluído com handle inválido: o draw continua e só os elementos
  correspondentes são nulos; mutação que restaure a recusa derruba o caso. Manter a recusa de formato/dispositivo
  sem `nullDescriptor` onde S13b a exige. Não se pede trocar a estrutura de `compact_texture_table.h`: o planejador
  pode usar sua representação de exclusão/nulo existente, mas precisa fechar essa fiação antes de mandar codar.

**Respostas às três perguntas.**
1. **Contagem:** a fórmula é a cardinalidade correta dos índices não negativos com
   `índice * passo + fim <= tamanho`, sem precisar saber o tamanho lógico de cada vetor compartilhado. O fim inclui
   todas as palavras realmente lidas, inclusive exclusões ativas. Não autoriza ler padding nem presume que todo
   registro fisicamente coberto contém um handle válido: B1 é necessário por isso. O binding ainda confere o tamanho
   atual e o mapeamento como hoje. Não relaxa comandos.
2. **Limite do índice:** `UMin(count-1)` é uma defesa simples e coerente com o caminho clássico; é aceitável como
   escolha explícita para índices fora do domínio, sem chamar essa escolha de reprodução exata da leitura original.
   Dentro do domínio não muda o índice. Um elemento nulo extra aproxima o tratamento do registro único, mas exige
   outro elemento no layout/payload e refazer as contas de limites. Não é obrigatório acrescentá-lo neste passo;
   registrar a decisão e o efeito fora da faixa no fechamento, sem alterar o registro único do S13c.
3. **Commit separado:** sim, facilita medir e bissetar o efeito em jogos que já rodam, com bump do sal do tradutor
   conferido em `native.h` e `shader_environment.cpp` (o cache consulta esse sal). Não prova que o FE não tenha
   índice fora da faixa; conferir IR/cache e manter o A/B e a imagem pedidos. A segunda mudança deve preservar a
   contagem dos casos do FE ou parar como o desenho já manda.

**Deixas para o fechamento.**
- **[D] S13d-D1 — declarar o alcance da palavra “exata”.** A seleção dinâmica preserva os índices válidos e é mais
  geral que o fallback fixo do fork (conferido em `texture_pass.cpp`, tag `4f5c5314`, comentário “changes in a loop”).
  Clamp de índice inválido escolhe a última textura; não se deduz sua semântica no guest da ausência de UB no host.
  Se necessário como mitigação, registrar o domínio relaxado e o destino conforme AGENTS 4.1; nada disso afrouxa comandos.
- **[D] S13d-D2 — contas largas e exclusões antes da contagem.** Calcular `offset+4`, fins de exclusão e cardinalidade
  em 64 bits, validar passo/campos e só então estreitar depois dos tetos. Hoje `Exclusions` é chamado depois da conta:
  o fechamento precisa trazê-las para o cálculo, mantendo a distinção entre campo malformado e nenhum registro que
  cabe. Testar `tamanho==fim`, um byte a menos, sobra que inclui só o handle e exclusão posterior, e proximidade de 2^32.
- **[D] S13d-D3 — não fixar 1.024 elementos como resultado novo sem os campos.** `98368 = 1024*96 + 64`;
  se `fim<=64`, a fórmula dá **1.025**, senão dá 1.024 (para fim válido dentro do passo). A contagem do risco 5 é a
  antiga; usar o offset normalizado e as exclusões do dump no relato. Para o teste `32*10+4`, o helper atual usa
  offset 8, fim 12, portanto a expectativa de 10 está consistente. Não prometer a mesma contagem para outro campo.

**Rodou:** leitura de desenho, contexto, tracker, tabela/registro único no runtime, índices IR/SPIR-V, limites e sal;
referência fixada do fork por leitura. **Não rodou:** harness, mutações, sonda do dump, build, jogo ou A/B:
desenho sem implementação, sem suspeita que exija repetir execução antiga. A ausência de limite adicional foi
conferida no `Texture` de SPIR-V (`OpAccessChain` usa o índice recebido). `git diff --check`. Qualidade das sombras,
custo e quantidade efetivamente aceita continuam por medir. **Fora da peça:** nenhum bloqueante independente novo.

### S13.41 Delta de S13d-B1 e decisão das deixas (planejador, 2026-11-12; sobre `0d62b5b`; volta ao revisor só pelo [B])

S13d-B1 aceito, sem contestação. Conferido em `renderer_vulkan/vk_graphics_pipeline.cpp`, `ConfigureImpl`: o lambda
`read_handle`, no ramo de tabela em buffer, lança `RuntimeError` ("Texture-handle record outside buffer", "Buffer-backed
texture handle outside descriptor tables"), e `buffer_handles` o chama para todos os elementos antes de olhar
`source.exclusions`. Um registro que o shader nem usa derruba o draw. A condição 1 de "Pare se" de S13.39 já era
verdadeira: o rascunho dependia de uma proteção que não existe nesse ramo. Esta seção altera S13.39 nos pontos abaixo.

**1. Resolução de elemento da tabela (acrescenta um terceiro commit, entre os dois de S13.39).**
- **Cabeçalho puro** (em `texture_cache/buffer_texture_record.h` ou vizinho, a forma é do codador): uma função que
  classifica **um elemento de tabela** a partir das palavras lidas, dos limites de TIC e TSC e das exclusões, e devolve
  o par `(tic, tsc)` e o motivo quando o elemento é nulo. Ordem, igual à do registro único (`ResolveBufferTextureRecord`):
  1. palavras do registro fora do tamanho com que a tabela foi traduzida: **nulo**, motivo "fora do buffer";
  2. campo de exclusão que casa: **nulo**, motivo "excluído" (o handle nem é validado);
  3. TIC ou TSC acima do limite: **nulo**, motivo "handle fora das tabelas";
  4. senão, o par.
  Campo de exclusão malformado (deslocamento além do passo) continua erro do draw: é defeito de tradução, não dado.
- **`buffer_handles` usa essa função para todo elemento, inclusive o de índice 0**, e não chama mais o `read_handle`
  que lança. O elemento nulo entra como hoje entra o excluído: `excluded[index] = 1`, com o par normalizado para
  `(0, 0)`, de modo que `CompactTextureTable::Build` nunca recebe TIC ou TSC inválido. A estrutura de
  `compact_texture_table.h` não muda; os outros elementos são preservados.
- **O `read_handle` que lança fica** para os chamadores que não são a tabela em buffer.
- **Sem `nullDescriptor`:** vale a regra que já existe para elemento excluído nesse ramo; se hoje ela é recusar o draw,
  continua recusando, com a mensagem atual. O codador confere e diz qual é.
- **Nada falha em silêncio:** contadores por motivo (fora do buffer, handle fora das tabelas; o excluído já é contado)
  na linha `Back thread tables and ranges`, e uma linha de log limitada por motivo, com endereço da tabela, índice e
  handle.
- **Chave do reaproveitamento:** a decodificação guardada (`BufferTextureHandles`) já compara os limites de TIC e TSC e
  os bytes; continua valendo, porque o nulo é função deles.

**2. Testes acrescentados.** Caso puro da função: tabela com um registro válido, um com handle acima do limite de TIC,
um acima do de TSC, um excluído **com handle inválido** e um fora do buffer: saem o par do válido e quatro nulos com o
motivo certo; a ordem exclusão antes de validação é cobrada pelo quarto. Mutações: validar antes de excluir (o quarto
vira "handle fora"); devolver erro em vez de nulo (restaura a recusa); não normalizar o par do nulo; trocar `>` por
`>=` no limite. A fiação em `buffer_handles` não tem harness: leitura na revisão do diff e Windows.

**3. Deixas.**
- **S13d-D1 incorporada:** "exata" em S13.39 passa a valer só para índice dentro da tabela e handle válido. Índice fora
  da faixa lê o último elemento (`UMin(count - 1)`) e elemento inválido lê a view nula: são escolhas definidas do
  host, não reprodução do que o console faria. Não é mitigação de 4.1: não há comportamento exato conhecido para
  relaxar. Fica dito no comentário do código e no log da linha `[BufferTexture]`.
- **S13d-D2 incorporada:** a contagem do item 2 de S13.39 é feita em 64 bits, com as exclusões calculadas **antes**
  dela (hoje `Exclusions` é chamado depois): `fim` é o maior fim entre o handle (`offset + 4`) e os campos de exclusão
  ativos; passo zero e campo malformado são recusas próprias, distintas de "nenhum registro cabe"; só depois dos tetos o
  valor é estreitado para 32 bits. Casos a mais: `tamanho == fim` (um elemento), um byte a menos (nenhum), sobra que
  cobre só o handle e não a exclusão posterior, e valores perto de 2^32.
- **S13d-D3 incorporada:** S13.39 não promete 1.024. `98368 = 1024 × 96 + 64`: com `fim <= 64` a fórmula dá 1.025. O
  relato diz a contagem com o deslocamento e as exclusões reais do dump.
- **Pergunta 2 de S13.39, decidida:** `UMin(count - 1)`, sem elemento nulo extra (parecer: aceitável e mais simples; o
  elemento extra mexeria no layout e nas contas de limite). O que a retomaria: sombra errada atribuível a índice fora da
  faixa.

**4. Ordem final dos commits:** (1) limite do índice e sal do tradutor; (2) resolução de elemento nulo na tabela;
(3) contagem pelos registros que cabem. O (3) só entra depois do (2): é ele que passa a contar registros que podem
não ser handle.

**5. "Pare se", no lugar da condição 1 de S13.39:** o ramo de tabela em buffer ter outro ponto, além de `read_handle`
e do laço de exclusões, que lance por dado do registro; ou `CompactTextureTable::Build` olhar o par de elemento
excluído de um jeito que a normalização para `(0, 0)` mude o resultado dos outros elementos.

### S13.42 Parecer do delta de S13d-B1 sobre `9bbe7220` (revisor, 2026-11-12)

**Veredito: aprovado. S13d-B1 fechado; [B] abertos: nenhum.** Alcance: S13.41 e o que altera em S13.39.

A resolução por elemento agora tem saída definida: fora do buffer, excluído ou handle além de TIC/TSC produz nulo;
exclusão precede validação do handle, e campo de exclusão malformado continua erro de tradução. O caso de índice 0
não escapa pela antiga leitura que lança. Normalizar nulos para `(0,0)` com `excluded=1` cabe na estrutura atual:
`CompactTextureTable::Build` inclui a exclusão na chave do par, conservando a distinção de um par válido `(0,0)`;
o payload já usa a marca de exclusão para a view nula. Isso atende ao bloqueante sem mudar a estrutura compacta.
As recusas exigidas por S13b sem nullDescriptor não são afrouxadas.

Os casos e mutações cobrados discriminam motivo, ordem de exclusão, par normalizado e limite inclusivo. A resolução
de nulos vem antes da contagem que passa a percorrer mais registros, em commit próprio. S13d-D1 a D3 foram decididas
sem infidelidade: clamp fora do domínio é escolha definida do host, sem promessa de equivalência ao console;
contagem larga com exclusões antes dela, sem valor fixo de 1.024. A prova de exatidão continua restrita a índice e
handle válidos, sem alterar comandos. O aumento de escopo do binding é o necessário a B1, visto neste delta.

- **[D] S13d-D4 — preservar a preparação da tabela ao retirar `read_handle(0)`.** Hoje essa chamada também valida
  raiz/tamanho/mapeamento, baixa dados coerentes e inicializa `buffer_texture_bytes`/base. O novo binding deve
  preservar essa preparação, separando-a da classificação do handle. “Fora do buffer” deve ser decidido **antes**
  de ler as palavras correspondentes, não depois de uma leitura insegura para alimentar a função pura. Essa fiação
  é ponto explícito para a revisão do diff; o teste puro não prova que o binding a usa. Acrescentar um caso de
  limite TIC/TSC exatamente igual ao permitido para discriminar a mutação `>` → `>=` já pedida.

**Rodou:** só leitura de S13.41 contra a lambda de binding atual, o registro único, `CompactTextureTable::Build`
e a marca de exclusão; conferência das decisões e ordem dos commits; `git diff --check`. **Não rodou:** build,
harness, mutações, dump ou jogo: desenho sem implementação; nenhuma execução antiga repetida. A validação de imagem,
limites e custo de S13.39 continua devida. **Fora do delta:** nada.

### S13.43 Desenho fechado do S13d (planejador, 2026-11-12; sobre `34f8a40`)

Substitui S13.39 e S13.41 para o codador. Pareceres: S13.40 e S13.42. Porte nenhum: o caminho é o nosso; a referência
(Fritchii `fritchii-v5.8.4`, `ir_opt/texture_pass.cpp`) usa uma textura fixa quando o handle muda em laço.

- **Problema (verificado):** `ir_opt/texture_pass.cpp`, no ramo de tabela depois do registro único, recusa a tabela
  cujo tamanho não é múltiplo do passo (`size % source->stride`). É o que recusa a forma A do Ocarina (as sombras:
  40 dos 51 erros de `CreateGraphicsPipeline` por partida; "table size 98368 bytes, stride 96"). No mesmo arquivo, o
  índice do descritor da tabela em buffer vai sem limite (`inst->SetArg(0, cbuf.buffer_source.enabled ? ... :
  UMin(...))`) e `backend/spirv/emit_spirv_image.cpp`, `Texture`, faz `OpAccessChain` com ele. Em
  `renderer_vulkan/vk_graphics_pipeline.cpp`, `ConfigureImpl`, `read_handle` lança para registro fora do buffer e para
  TIC ou TSC acima do limite, e `buffer_handles` o chama para todo elemento antes de olhar as exclusões.
- **Mecanismo, três commits nesta ordem:**
  1. **Limite do índice.** Com `count > 1` e `buffer_source.enabled`, o argumento passa a
     `UMin(dynamic_offset, count - 1)`. Sobe `Shader::Ampere::NATIVE_TRANSLATOR_SALT` (conferir em `native.h` e
     `shader_environment.cpp` que o cache o consulta). Um comentário no ponto diz: índice fora da tabela lê o último
     elemento; é escolha definida do host, não o que o console faria.
  2. **Elemento nulo na tabela.** Função pura (em `texture_cache/buffer_texture_record.h` ou vizinho) que classifica um
     elemento a partir das palavras, dos limites de TIC e TSC e das exclusões, nesta ordem: (a) palavras fora do
     tamanho da tabela: nulo, "fora do buffer"; (b) exclusão que casa: nulo, "excluído", sem validar o handle;
     (c) TIC ou TSC **acima** do limite (`>`, o limite é inclusivo): nulo, "handle fora das tabelas"; (d) o par.
     Campo de exclusão malformado continua erro do draw. `buffer_handles` usa a função para todo elemento, inclusive o
     de índice 0; o nulo entra com `excluded[index] = 1` e o par normalizado para `(0, 0)`.
     **A preparação que hoje vem junto de `read_handle(desc, 0)` é preservada e separada da classificação** (S13d-D4):
     validar raiz, tamanho e mapeamento, baixar os bytes coerentes, preencher `buffer_texture_bytes` e a base. "Fora do
     buffer" é decidido **antes** de ler as palavras do registro. O `read_handle` que lança continua para os outros
     chamadores. Contadores por motivo na linha `Back thread tables and ranges` e uma linha de log limitada por motivo
     (endereço da tabela, índice, handle).
  3. **Contagem pelos registros que cabem.** Em 64 bits, com as exclusões calculadas antes: `fim` = o maior fim entre o
     handle (`offset + 4`) e os campos de exclusão ativos; `elementos = tamanho >= fim ? (tamanho - fim) / passo + 1 :
     0`. Sai a recusa "the size is not a multiple of the stride"; entra "no whole record fits". Passo zero e campo
     malformado são recusas próprias. Tamanho zero, acima de 32 bits, o teto de 16.384 e os três limites do dispositivo
     ficam, comparados com a contagem nova; só depois o valor é estreitado. A linha `[BufferTexture]` do início
     (`vk_pipeline_cache.cpp`) diz a regra nova.
- **Dono, thread e lifetime:** não muda. Tradução onde já acontece; o binding na thread de trás, em `ConfigureImpl`.
- **Não muda:** o registro único do S13c; o teto de 16.384; compute e OpenGL; o formato do cache em disco;
  `compact_texture_table.h`; a regra para elemento excluído sem `nullDescriptor` (o codador diz qual é e a mantém).
- **Testes:**
  - `sh tools/native-shader-harness/ir_suite.sh '[buffer-texture-index]'` (`src/tests/video_core/native_shader.cpp`):
    o caso `32 * 10 + 4` vira tabela de 10; `tamanho == fim` dá 1 e um byte a menos dá a recusa nova; sobra que cobre o
    handle e não a exclusão posterior; valores perto de 2^32; teto e limites pela contagem nova; `UMin` com
    `count - 1` no IR da tabela em buffer, ausente no registro único; o tamanho do Ocarina (98.368, passo 96) com o
    deslocamento e as exclusões do dump, e a contagem dita no relato (1.024 ou 1.025).
  - Função pura do elemento: um válido, TIC acima, TSC acima, **TIC e TSC exatamente no limite** (válidos), excluído
    com handle inválido, fora do buffer.
  - **Mutações, por asserção:** contagem com um a mais e um a menos; ignorar o deslocamento; ignorar a exclusão no
    `fim`; sem `UMin`; `UMin` com `count`; validar antes de excluir; erro em vez de nulo; par do nulo não normalizado;
    `>` por `>=` no limite.
  - Sonda `tools/native-texture-handle-probe` no dump do Ocarina: quantos dos 54 programas passam a traduzir.
- **Medidas e validação (Windows; o braço antigo é o pai no commit anterior ao item):** Ocarina na cabana, `Bc3`,
  15 s parado e 2 a 3 min andando, duas partidas seguidas: sombras contra a captura do Fritchii; erros de
  `CreateGraphicsPipeline` por partida (de 43–51 para ~11); draws sem pipeline por quadro; `Total Pipeline Count` maior
  na segunda partida; as linhas `trabalho D2` (recusas em ms por minuto) e quadros acima de 70 ms na segunda partida;
  custo: trás por quadro, spans `handles`, `push images`, `resolve`, linha `Back thread tables and ranges`, os
  contadores de nulo; quedas por minuto, `1% low` e média. FE na praça: imagem igual, quadro contra a âncora.
  **Derrubaria:** sombra ou textura errada num jogo de referência; queda do driver; custo acima de 5% no quadro do
  Ocarina andando ou do FE (aí entra a reserva de S13.39, item 8, como mitigação com desenho).
- **Deixas do revisor:** S13d-D1, D2 e D3: incorporadas (S13.41). Pergunta 2 de S13.39: `UMin(count - 1)`, sem elemento
  nulo extra. S13d-D4: incorporada (item 2, a preparação preservada e a ordem da decisão "fora do buffer"); o caso do
  limite exato está nos testes.
- **Pare se:** o ramo de tabela tiver outro ponto, além de `read_handle` e do laço de exclusões, que lance por dado do
  registro; separar a preparação da classificação exigir mudar quem baixa os bytes ou em que momento; a contagem nova
  mudar o número de elementos de alguma tabela do FE; subir o sal pedir mudança de formato do cache.

### S13.44 Relato: S13d, a forma A (sombras do Ocarina) na tabela de textura em buffer (codador, 2026-11-12; `4b792cb..018037b`)

Três commits, na ordem de S13.43. Base do prompt: `ed445f6`; os três commits foram rebaseados sobre `4b792cb` (o `dev` só ganhou docs no meio).

**1. Limite do índice (`IDX1`).** `texture_pass.cpp`, onde o índice do descritor é posto na instrução: com `count > 1` e
`buffer_source.enabled`, o argumento é `UMin(dynamic_offset, count - 1)`, sem o deslocamento do clássico, com o comentário de
que é escolha definida do host (verificado). `NATIVE_TRANSLATOR_SALT` sobe de `…a00005` para `…a00006`; o cache o consulta
em `shader_environment.cpp`, `GenericEnvironment::Analyze` (o hash do programa nativo leva o sal) e na leitura do cache
(`stale = salt != NATIVE_TRANSLATOR_SALT`): sem mudança de formato (verificado). Os casos que esperavam o índice cru na
instrução (`Buffer-backed texture arrays retain record indices…`, `Buffer texture choices preserve…`, os três de
`[buffer-texture-forms]` com viés) passam por um helper de teste, `TableIndex`, que exige o `UMin` com `count - 1`.

**2. Elemento nulo na tabela (`IDX2`).** `buffer_texture_record.h`: `ClassifyTableElement` (campo de exclusão malformado é
defeito do programa; (a) palavras além do tamanho: nulo, decidido antes de ler o registro; (b) exclusão que casa: nulo, sem
olhar o handle; (c) TIC ou TSC acima do limite inclusivo: nulo; (d) o par), `DecodeTableElements` (todo elemento, o 0
inclusive; nulo com `excluded = 1` e par `(0, 0)`; pára e avisa no campo malformado) e `TableElementWarnings` (8 linhas por
motivo). `vk_graphics_pipeline.cpp`, `ConfigureImpl`: a preparação que vinha com `read_handle(desc, 0)` virou
`prepare_buffer_table(desc, download)`, com o mesmo código na mesma ordem (raiz, tamanho, mapeamento, download, bytes, base);
`buffer_handles` a chama e depois decodifica; `read_handle` continua lançando para os outros chamadores e chama a mesma
preparação. O campo malformado continua `throw` ("Invalid buffer texture exclusion field"). Contadores por motivo
(`table_element_outside`, `_excluded`, `_handle_limits`) na linha `Back thread tables and ranges`, contados na decodificação
(não no reuso da tabela decodificada); linha de log `Buffer-backed texture table <base> (CB…, field, stride, bytes,
elements): element N is <motivo>; handle <palavra | not read>; sampling a null view`.

**3. Contagem pelos registros que cabem (`IDX3`).** `buffer_texture.h`, `CountTableRecords` (função pura): tamanho zero,
palavra alta, passo zero, campo de exclusão fora do registro e "no whole record fits" são recusas próprias; `fim = max(campo do
handle + 4, campos de exclusão ativos + 4)` e `elementos = (tamanho - fim) / passo + 1`, em 64 bits. `texture_pass.cpp`
calcula as exclusões antes, passa a contagem ao teto e aos três limites (agora num `above` comum) e só depois estreita. A
mensagem de recusa passou a dizer também o campo (`field N`). A linha `[BufferTexture]` do início diz a regra nova.
`tools/native-texture-handle-probe`: `CBUF_WORDS` e `DEVICE_LIMIT` (README).

**Pare se, conferido (verificado):**
- No ramo de tabela, o que lança além de `read_handle` e do laço de exclusões é a preparação (raiz, tamanho, mapeamento: não é
  dado do registro) e `CompactViewLookups` (inconsistência interna). Nada mais lê o registro.
- Separar a preparação não mudou quem baixa nem quando: o download continua na primeira chamada do descritor no draw, antes de
  qualquer leitura de registro.
- A contagem nova não muda tabela que já era aceita: o campo do handle fica a até `passo - 4` (`buffer_texture.h`,
  `MakeAddress` e o caso de select) e o de exclusão também (senão é recusa), então `fim <= passo`, e para `tamanho = k × passo`
  dá `(k × passo - fim) / passo + 1 = k`. O FE não pode mudar por aqui (dedução do código; o dump do FE não está no repositório).
- O sal não pediu mudança de formato do cache.

**Ocarina (sonda sobre o dump de S13, `CBUF_WORDS=0:1320=98368`):** os 500 usos da forma A, em 54 programas, são `cb0+1312
field 0 stride 96`, **sem campo de exclusão**. Contagem: **1.025** (o 1.025º handle termina no byte 98.308). Com
`DEVICE_LIMIT=1048576`, 868 de 868 programas traduzem (antes, os 54 caíam na recusa da tabela). Com a política de reserva do
tradutor (limites 1.024, quando o dispositivo diz 0), os 54 continuam recusados, agora por "above the per-stage sampled image
limit, limit 1024": a tabela tem um elemento a mais que esse limite. O limite real da RTX 5060 Ti não está no log; `NVIDIA`
costuma reportar 1.048.576 (hipótese). O elemento 1.024 começa no byte 98.304, que na leitura de passo 32 é o byte 0 do
registro 3.072, não um campo de handle: se não for handle válido, a decodificação o dá como nulo; se for, é a textura que o
índice fora da tabela lê pelo `UMin` (hipótese; o jogo não deveria chegar a ele).

**Regra para elemento excluído sem `nullDescriptor` (mantida, verificado):** o elemento nulo usa `NULL_IMAGE_VIEW_ID`, a view
nula do cache (imagem 2D de cor); por isso `BufferTexture::Support` recusa na tradução, sem `nullDescriptor`, as formas que
precisariam de nulo tipado (`ColorArray2D` e `Dref` com profundidade). A forma A é `Dref` de `Color2D` com profundidade: só
entra com `nullDescriptor`.

**Pontos para o planejador:**
1. **Lookup do TIC 0 e do TSC 0 (verificado no código, efeito hipótese).** O par normalizado `(0, 0)` entra em `unique_tics` e
   `unique_tscs` (`compact_texture_table.h`, `Build`), então uma tabela com elemento nulo faz o cache resolver o TIC 0 e o TSC
   0 do jogo, como um elemento comum; a view usada é a nula, mas o lookup pode criar uma imagem do TIC 0. Antes, o excluído
   resolvia o próprio handle; o nulo por limite ou fora do buffer derrubava o draw. É o problema que S13c-D6 resolveu para o
   registro único (`BindNullRecord`); para a tabela, mexer em `compact_texture_table.h` estava fora do escopo.
2. **Programas não nativos (hipótese).** O sal só entra no hash de programas nativos (`Analyze`); um programa Maxwell que
   chegasse à tabela em buffer guardaria o código antigo no cache. Não achei jogo que faça isso; `CACHE_VERSION` não foi tocado.
3. **A política de reserva de 1.024** recusa a tabela de 1.025 do Ocarina num dispositivo que reporte 0 nos limites. A rodada
   mostra se é o caso (a recusa diria "limit 1024").

**Lacunas locais decididas:** `CountTableRecords` em `buffer_texture.h` e `DecodeTableElements` em `buffer_texture_record.h`
(funções puras, para que a contagem, o "erro em vez de nulo" e o par normalizado tenham mutação por asserção na nuvem); o
helper de teste `TableIndex`; contadores na decodificação e não por draw; o excluído pela tag conta mas não gera linha de log
(é escolha do shader); a mensagem de recusa ganhou o campo; o `failure == 1` de `Buffer-backed texture arrays retain…`
(tamanho 40.959) passa a ser tabela de 256 no commit 3; um caso novo de `TexturePass` com campo de exclusão real (programa
com o `If` da tag, no molde de `Heterogeneous buffer texture records…`) cobre a ligação das exclusões à contagem.

**Verificação (nuvem):**
- `ir_suite.sh '[buffer-texture-index],[buffer-texture-forms],[buffer-texture-record]'` mais os dois casos antigos: 53 casos / 51.794 asserções.
- `[native-shader]` caso a caso, contra a base `ed445f6` no mesmo executor: 390 casos com o mesmo código de saída nos dois
  (as falhas e `SIGSEGV` que já existiam são as mesmas), mais 9 novos passando.
- Mutações, todas por asserção: `buffer_texture_record_mutants.py` 64 de 64 (19 novas do item 2), controle 0 de 17;
  `texture_pass_mutants.py` 28 de 28, controle 0 de 20 (novas: as duas do índice, as duas da ligação das exclusões à contagem, `limit-one-too-few`, `per-stage-limit-ignored`; as do teto e da recusa reescritas para o código novo; as 4 que passam pelo caso com tag refeitas depois do último ajuste do caso); `buffer_texture_mutants.py`, as 11 novas da contagem: 11 de 11, controle 0 de 33. As do item 1 (sem `UMin`;
  `UMin` com `count`) também derrubaram 2 casos cada na mão, antes de virar mutação permanente.
- `msvc-check 4b792cb` (depois do rebase): 9 arquivos, 9 verificados, 0 achados.
- Dois casos novos foram ajustados para falhar por asserção sob mutação, não por exceção (o executor recusa `REQUIRE` dentro de lambda chamado em `CHECK`, `FAIL_CHECK` e `REQUIRE_NOTHROW` que lança).
- Sonda: acima.

**Não rodou:** jogo e `tests.exe` (Windows); a suíte inteira de `buffer_texture_mutants.py` (só as 11 novas; os padrões antigos
continuam únicos no arquivo, conferido); `vk_graphics_pipeline.cpp`, `vk_pipeline_cache.cpp` e `back_thread_stats.cpp` não
compilam na nuvem (o `msvc-check` os analisou).

**Para o Windows (S13.43, "Medidas e validação"):** o log da partida diz se o limite do dispositivo aceita 1.025 (nenhuma linha
`limit 1024`); as linhas `Buffer-backed texture table … element N is …` e os três contadores novos em `Back thread tables and
ranges` dizem quantos elementos viram nulos; a primeira partida depois do build retraduz tudo (o sal mudou).

```text
Item: S13d. Commits: `4b792cb..018037b` (3 commits). Relato: `native-shader-gaps.md` S13.44.
Harnesses: ir_suite da área: 53 casos / 51.794 asserções; [native-shader] caso a caso igual à base mais 9 novos.
Mutações: record 64/64 (controle 0/17); texture_pass 28 de 28, controle 0 de 20 (novas: as duas do índice, as duas da ligação das exclusões à contagem, `limit-one-too-few`, `per-stage-limit-ignored`; as do teto e da recusa reescritas para o código novo; as 4 que passam pelo caso com tag refeitas depois do último ajuste do caso); buffer_texture (novas) 11 de 11, controle 0 de 33; todas por asserção.
msvc-check: 9 file(s): 9 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (sobre `4b792cb`).
Não compilou na nuvem: vk_graphics_pipeline.cpp, vk_pipeline_cache.cpp, back_thread_stats.cpp.
Só o Windows confirma: sombras do Ocarina, limite do dispositivo >= 1.025, nulos por partida, FE igual.
Custo esperado: decodificação de tabela em buffer (por draw que não reusa a tabela), Ocarina e FE; medir como S13.43.
Lacunas locais decididas: funções puras CountTableRecords e DecodeTableElements; TableIndex; contadores na decodificação.
Parei por: fim da entrega.
```

### S13.45 Parecer do diff do S13d sobre `c392820` (revisor, 2026-11-12)

**Veredito: aprovado. [B] abertos: nenhum.** Peças: `acc2ff8`, `8574c45`, `018037b`, contra S13.43 e relato S13.44.
A aprovação é do diff; imagem, limites reais e custo continuam pendentes no Windows.

**Fidelidade (verificado por leitura).** Os três efeitos estão separados e na ordem fechada. O índice da tabela passa
por `UMin(index, count-1)`, sem o shift clássico; o registro único permanece fora desse clamp. O sal sobe para
`…a00006`; `GenericEnvironment::Analyze` e a leitura do cache o consultam para programas nativos. A escolha fora do
domínio está declarada como comportamento do host, sem alegar equivalência ao console.

`prepare_buffer_table` conserva o código e a ordem anteriores: raiz/tamanho/mapeamento, download coerente por segmento,
base e bytes. `buffer_handles` chama essa preparação antes de decodificar; os outros chamadores de `read_handle`
conservam os erros e a condição de download de índice 0. O classificador confere o fim de todas as palavras antes
que o callback leia qualquer uma; a exclusão precede o handle, e os limites TIC/TSC são inclusivos. O índice 0 passa
pelo mesmo classificador. Campo de exclusão malformado continua erro; os outros nulos têm par `(0,0)` e marca de
exclusão. Contadores na decodificação e avisos limitados estão ligados. A opção de não logar exclusão pela tag é
compatível com seu significado de escolha do shader; ela continua contada. S13d-D4 atendida, inclusive teste dos limites exatos.

`CountTableRecords` calcula fim/contagem em u64 e recebe as exclusões antes de contar; teto e três limites precedem
o estreitamento. O handle chega com campo normalizado dentro do passo (`MakeAddress` e select); exclusões ativas
fora dele recusam. Para tamanhos anteriormente aceitos, múltiplos do passo, a contagem permanece igual. A afirmação
sobre FE é dedução desse invariante, não resultado de uma execução do FE. A regra sem `nullDescriptor` não foi
relaxada: `BufferTexture::Support` ainda recusa os tipos que precisam do nulo tipado.

- **[D] S13d-D5 — o nulo da tabela ainda resolve índices zero do jogo.** Conferida a cadeia `DecodeTableElements`
  → `CompactTextureTable::Build` → `add_compact_block`/`CompactViewLookups` → `VisitImageView`/`GetSamplerId`:
  o `(0,0)` entra nos bancos, e o TIC 0 pode criar/preparar uma imagem antes de a expansão substituir a view por
  `NULL_IMAGE_VIEW_ID`. O sampler vem da TSC 0. A chave de par distingue válido `(0,0)` de excluído `(0,0)`, portanto
  não confunde os resultados amostrados por essa identidade. É a limitação já descrita em S13c-D6, agora na tabela.
  Não demonstrei crash nem amostragem errada; fica [D], sem promover o risco hipotético a bloqueante. A aprovação não
  prova que interpretar TIC/TSC arbitrárias seja inofensivo. Alternativa: propagar os IDs nulos do host sem lookup
  dos elementos excluídos, preservando consultas dos elementos válidos, com caso que observe quais consultas ocorrem.
- **[D] S13d-D6 — fallback de 1.024 não aceita a forma A de 1.025.** A conta `(98368-4)/96+1=1025` está correta;
  o último handle termina em 98.308. Não cabe truncar para 1.024 para fazer passar. O limite de reserva permanece
  conservador e a recusa é explícita. Confirmar os limites reais e a ausência de `limit 1024` na rodada; a sonda
  com `DEVICE_LIMIT=1048576` não prova que o dispositivo do usuário anuncia esse valor. Não se pede trocar a política.
- **[D] S13d-D7 — invalidar cache de Maxwell se ele alcançar este caminho.** O clamp muda o caminho comum de
  `TexturePass`, mas o sal alterado só invalida programas nativos. Não há ocorrência demonstrada de tabela em buffer
  num programa Maxwell de referência. Manter a limitação registrada; se aparecer, a identidade do cache também
  precisa cobrir essa mudança. Não é evidência de falha nas partidas nativas tratadas aqui.

**Validação conferida, sem repetir:** casos do IR/clamp, registro único, limites, cauda com exclusão, u64 e 1.025;
classificação antes de ler, tag antes do handle, limite exato, nulo normalizado e índice 0. Runners/mutações e registro
conferidos contra S13.44: 53 casos / 51.794 asserções na área; 390 casos com o mesmo código de saída da base e
9 novos passando (isso não significa suíte inteira saudável); record 64/64, controle 0/17; texture_pass 28/28, 0/20;
contagem 11/11 novas, 0/33. `msvc-check` 9/9, 0 achados; sonda 868/868 com o limite aumentado, conforme relato.
**Rodou:** só leitura de diffs, preparação, consumidores, cache, testes e runners; `git diff --check` dos documentos.
**Não rodou:** testes, mutações e sonda já relatados; novo build, MSVC, link, jogo ou A/B. Os três .cpp indicados em
S13.44 continuam sem compilação nesta revisão. **Fora do diff:** consumidores da tabela e do cache lidos para D5/D7;
nenhum outro achado. A rodada de S13.43 permanece devida, com sombras, nulos, segunda partida e custo FE/Ocarina.

### S13.46 Rodada no Windows do S13d e dos shaders de S15: os programas traduzem, a sombra não aparece (planejador, 2026-11-12; build `d89f3c5`)

Rodada do usuário ("não mudou nada perceptível no jogo"): zips `vibeden-logs-20261112-064032` (Ocarina, duas partidas;
a segunda com `dump_guest_shaders`) e `vibeden-logs-20261112-064913` (Bananza, Kirby Air Riders, FE), mais um zip de
dump. Partida de referência em `docs/logs/2026-11-12-s13d-shaders-d89f3c5/` (Ocarina `063707`, sem dump). Grau: medido,
uma partida por jogo; contagens lidas nos logs.

**O que a rodada confirma (medido):**
- **A forma A traduz.** As recusas de pipeline gráfico por sessão caíram de 54 em 48 combinações (7.10.33) para **15**
  (todas `Unresolved buffer-backed texture expression Phi`, o B3), mais 3 (uma combinação) na partida com dump: tabela de
  180.225 elementos, acima do teto de 16.384. Nenhuma linha `limit 1024`: o dispositivo aceita a tabela de 1.025
  (S13d-D6 resolvida). Linha `[BufferTexture]` com a regra nova presente.
- **Nenhum elemento nulo decodificado:** os três contadores `null table elements decoded (S13d)` ficam em 0/s e não há
  linha `Buffer-backed texture table … element N is …`.
- **B1 no ar:** 10 linhas `lowers 2 swizzled adds with move lanes (0xeb)`; nenhuma recusa "native swizzled add mode",
  "native shared increment mode" nem "native register shadowing mode" (lote A e B1 validados no log).
- **Janela do FrameStats:** `janela 4 s` na linha `ligado` das cinco partidas.
- FE, Bananza e Kirby abrem; FE e Kirby sem recusa de pipeline. Bananza: 22 recusas "native unclosed reconvergence
  scope" (não há partida anterior do Bananza guardada para dizer se é de antes; **não conferido**).

**Por que a sombra não aparece (verificado no log e no código; a causa da imagem é hipótese).** Os programas da forma A
agora rodam, e a view que eles recebem é **nula**. O aviso de `pipeline_helper.h`, `make_sampled`, sai 16 vezes (o teto
dele) nas duas partidas, sempre o mesmo caso:

`Buffer-backed texture entry 0 (CB0+0x520, field 0x0) has format 40, expected type 2 with depth, … 256x256 layers 1;
sampling a null view (aspect is not depth)`

- `CB0+0x520` é o `cb0+1312` da forma A (S13.44). O descritor é de comparação de profundidade; o elemento 0 da tabela
  aponta uma textura **de cor**, `R16_FLOAT` (formato 40 de `surface.h`), 256×256 (índices de TIC 7981, 8105, 10888).
- `SelectBufferTextureView` (`texture_cache/buffer_texture_view.h`) devolve `NullNotDepth` para descritor de
  profundidade com view de aspecto de cor: regra do S13b (S13.7: a VUID 06479 do Vulkan pede o recurso de comparação de
  profundidade no formato). **A regra faz o que foi desenhada para fazer; o jogo é que compara contra uma textura de cor.**
- **O Fritchii liga a view como está** (`fritchii-v5.8.4`, `pipeline_helper.h`, `PushImageDescriptors`:
  `image_view.Handle(desc.type)` e `sampler.HandleFor(image_view, desc.is_depth)`, sem olhar o aspecto), e é ele que
  mostra as sombras na placa do usuário. Pela especificação o resultado é indefinido; na NVIDIA, pelo que o fork mostra,
  a comparação sai contra o canal R.
- **O que não se sabe:** (1) se todos os usos caem nesse caso: o aviso tem teto de 16 e todos foram o elemento 0; não há
  contador por motivo; (2) se essa textura de 256×256 é mesmo o mapa de sombra (o alvo `D32_FLOAT` de 1.343 a 1.920 de
  7.10 é outro) ou um padrão para luzes sem sombra; (3) se ligar a view basta para a sombra aparecer, ou se ainda
  faltam os 15 programas do `Phi`, os 6 de `ISBERD` (18.432 recusas na partida) e os computes da barreira (5.120).

**Outros números da partida (Ocarina `063707`, sem dump):** janela 90 a 110 s: 29,7 FPS, 1.333 draws por quadro; 91 draws
falhados, 48 linhas de recusa de `ISBERD`. A partida com dump (17,4 FPS, 2.684 draws) não serve de medida. O
`perf_report` acusa `SELF-CHECK FAILED` no Bananza e no FE (CSV contra as linhas `[FrameStats]`): a conferir se é a
janela de 4 s contra os relatórios de 5 s da thread de trás; vai ao codador junto do delta do FrameStats.

**Decisão: experimento por política, porte do comportamento do fork, e o diagnóstico que faltou** (pedido em S13.47).

### S13.47 Pedido: view de cor num descritor de comparação da tabela em buffer, como política, e contagem por motivo (planejador, 2026-11-12; caminho curto de compatibilidade; sobre `8128e17`)

- **Origem:** Fritchii `fritchii-v5.8.4`, `src/video_core/renderer_vulkan/pipeline_helper.h`, `PushImageDescriptors`
  (liga a view do registro seja qual for o aspecto). Porte próprio, pequeno; o padrão de hoje **não muda** neste pedido.
- **O que o jogo mostra hoje:** S13.46 (sem sombras; 16 de 16 avisos são `aspect is not depth` no elemento 0 da forma A).
- **Mecanismo, dois commits:**
  1. **Diagnóstico.** Em `make_sampled`: contar por motivo as escolhas diferentes de `Use` e de `NullEmpty`
     (`NullInteger`, `NullNoHandle`, `NullNotDepth`, `NullNoDepthCompare`) na linha `Back thread tables and ranges`, sob
     `BackStats::Enabled()`; e trocar o teto "os 16 primeiros avisos" por **um aviso por combinação distinta** de
     (escolha, formato, tipo do descritor, profundidade), até 32 combinações, depois uma linha dizendo que o teto foi
     atingido. Sem isso a rodada não diz se o caso é um ou vários.
  2. **Política L4** `buffer_table_depth_on_color` (`core/policy_registry.h`), modos `null` (padrão, `compat`: o de
     hoje) e `bind` (`experimental`): com `bind`, um descritor de profundidade cuja view tem aspecto **de cor**, formato
     não inteiro e handle do tipo é ligado como está (a entrada de `SelectBufferTextureView` ganha o modo; stencil
     puro e formato inteiro continuam nulos nos dois modos). A linha `[Policy] effective` mostra o valor; o contador do
     commit 1 ganha `bound color under depth compare` para o modo `bind`. `docs/env-switches.md` no mesmo commit.
- **Mitigação declarada (4.1), só no modo `bind`:** amostrar com comparação um formato sem o recurso de comparação de
  profundidade é indefinido pelo Vulkan (VUID 06479); o exato seria comparar no shader contra o canal lido. Fica como
  experimento até a rodada; o destino (virar padrão por propriedade do dispositivo, ou o mecanismo exato) decide-se com
  a imagem. Nada muda para quem não liga a política.
- **Testes:** os casos de `SelectBufferTextureView` ampliados com o modo (cor × profundidade × `null`/`bind`; stencil
  e inteiro iguais nos dois); mutações: `bind` aceitando stencil; `bind` aceitando inteiro; `null` aceitando cor.
  `policy-harness` com a política nova. Combinações distintas do aviso: função pura com caso (33 combinações).
- **Não fazer:** mudar o padrão; mexer no caminho clássico (fora da tabela em buffer); comparar no shader.
- **Pare se:** o modo `bind` pedir mudança no sampler (`HandleFor`) ou no tipo da imagem no SPIR-V.
- **Windows:** Ocarina, cabana, com `EDEN_POLICY=buffer_table_depth_on_color=bind` e sem: sombras; a linha dos
  contadores por motivo; a validação do Vulkan, se ligada, vai reclamar da VUID no modo `bind` (esperado).

### S13.48 Relato: view de cor num descritor de comparação, como política, e contagem por motivo (codador, 2026-11-12; `d89cf36..b9867e4`)

Dois commits, na ordem de S13.47. Porte próprio do comportamento do Fritchii `fritchii-v5.8.4`
(`renderer_vulkan/pipeline_helper.h`, `PushImageDescriptors`, que liga a view seja qual for o aspecto); o padrão não muda.

1. **`88ccf5f`, diagnóstico.** `make_sampled` (`pipeline_helper.h`) conta cada view nula de registro por motivo
   (`NullInteger`, `NullNoHandle`, `NullNotDepth`, `NullNoDepthCompare`; `NullEmpty` e `Use` não contam) na linha
   `Back thread tables and ranges` (`null views of buffer-backed records (S13.47): …`), sob `BackStats::Enabled()`. O teto de
   16 avisos virou `BufferTextureViewWarnings` (`buffer_texture_view.h`, função pura): um aviso por combinação distinta de
   (escolha, formato, tipo do descritor, profundidade), até 32, depois uma linha dizendo que o teto foi atingido, e nada
   mais. A contagem é por `make_sampled`: por par distinto numa tabela compacta, por elemento no resto (dito no comentário
   do contador).
2. **`b9867e4`, política L4** `buffer_table_depth_on_color` (`core/policy_registry.h`): `null` (padrão, `compat`) e `bind`
   (`experimental`, com a nota de mitigação). `SelectBufferTextureView` ganha o campo `bind_color_under_depth` e a escolha
   `UseColorUnderDepth`: descritor de profundidade, view de aspecto **de cor**, formato não inteiro, handle do tipo e a
   política em `bind`. Stencil puro, combinado, sem aspecto e inteiro continuam nulos nos dois modos. `make_sampled` liga a
   view e conta `bound colour under depth compare` na mesma linha. `docs/env-switches.md` com a linha da política.

**Pare se, conferido (verificado):** `Sampler::HandleFor` (`vk_texture_cache.cpp`) monta a chave do sampler sem olhar
`is_depth` (a comparação vem do TSC do jogo), e o tipo da imagem no SPIR-V é o do descritor, que não muda: o modo `bind` não
pediu nada no sampler nem no SPIR-V.

**Mitigação declarada (4.1), só no modo `bind`:** evidência em S13.46 (16 de 16 avisos `aspect is not depth`, view
`R16_FLOAT`); relaxa a exatidão do dado amostrado (comparação contra um formato de cor, indefinida pelo Vulkan, VUID 06479);
o exato seria comparar no shader; volta ao exato com o padrão `null`; log: `[Policy] effective` e o contador; derrubaria:
sombra errada ou queda do driver com `bind`. A entrada em `handoff-planner.md` 5 é do planejador.

**Testes (`native_shader.cpp`, `[buffer-texture-view]`):** a matriz de `SelectBufferTextureView` ganhou o modo (320 casos,
antes 160) e os casos nomeados de S13.47; `The null views of buffer-backed records warn once per combination, up to a
limit` (cada campo faz combinação própria; 33 combinações: 32 avisos, a linha do teto, silêncio, repetições). `policy.cpp`:
dois casos da política nova; a linha `effective` termina com ela (as expectativas antigas ganharam o sufixo).

**Verificação:**
- `ir_suite.sh '[buffer-texture-view]'`: 2 casos / 1.340 asserções.
- `buffer_texture_view_mutants.py`: 13 de 13 depois do commit 1 (4 novas do aviso) e as 4 do commit 2 (`bind` aceitando
  stencil; `bind` aceitando inteiro; `null` aceitando cor; `bind` virando `Use` comum), controle 0 de 2, por asserção.
  **Lacuna local:** a primeira versão do caso do aviso enchia a lista num laço "até ficar cheia"; o mutante que ignora o
  formato o deixava em laço infinito (o processo morreu por memória). O laço passou a ter contagem fixa.
- `policy-harness/run.sh`: 46 casos / 403 asserções em cada execução, mais os processos isolados; `mutants.sh`: 49 de 49
  (5 novas: padrão `bind`, projeção invertida, projeção lendo a política vizinha, `bind` classificado `compat`, sem nota).
- `msvc-check d89cf36`: 7 arquivos, 7 verificados, 0 achados.

**Não rodou:** jogo. `pipeline_helper.h` e `back_thread_stats.cpp` só compilam no Windows (o `msvc-check` os analisou).

**Para o Windows (S13.47):** Ocarina, cabana, com `EDEN_POLICY=buffer_table_depth_on_color=bind` e sem: sombras; a linha
dos contadores por motivo e `bound colour under depth compare`; os avisos por combinação; a validação do Vulkan, se ligada,
reclama da VUID 06479 com `bind` (esperado).

```text
Item: S13.47. Commits: `d89cf36..b9867e4` (2 commits). Relato: `native-shader-gaps.md` S13.48.
Harnesses: ir_suite [buffer-texture-view] 2 casos / 1.340 asserções; policy-harness 46 casos / 403 asserções.
Mutações: buffer_texture_view 17 (13 + 4) por asserção, controle 0/2; policy 49/49.
msvc-check: 7 file(s): 7 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: pipeline_helper.h, back_thread_stats.cpp (analisados pelo msvc-check).
Só o Windows confirma: sombras com bind; contadores por motivo; avisos por combinação.
Custo esperado: um contador e uma busca numa lista de até 32 por view nula, com as estatísticas ligadas; com elas
desligadas, a busca na lista continua por view nula (a do teto de 16 era um inteiro).
Lacunas locais decididas: BufferTextureViewWarnings puro; escolha nova UseColorUnderDepth; laço de contagem fixa no teste.
Parei por: fim da entrega.
```

### S13.49 Rodada do experimento `bind`: não muda a imagem, e o caso é raro (planejador, 2026-11-12; build `23e3908`)

Uma partida do usuário, Ocarina, perfil `bind`, andando desde o começo ("nada mudou no visual"). Zip
`vibeden-logs-20261112-083624`; partida em `docs/logs/2026-11-12-bind-23e3908/`. Grau: medido, uma partida curta.

- **A política estava ligada:** `[Policy] effective … buffer_table_depth_on_color=bind (origin: EDEN_POLICY; …)`.
- **Os contadores novos ficam todos em `0/s` nos 12 relatórios:** `integer format`, `no view of the type`, `aspect is
  not depth`, `no depth comparison` e **`bound colour under depth compare`**. Nenhum aviso por combinação.
- **Leitura:** o caso de S13.46 (textura de cor sob descritor de comparação) acontece poucas vezes por sessão, abaixo de
  uma por segundo; os 16 avisos de antes eram o teto de um evento raro, não o caminho das sombras. **Retirada** a
  hipótese de S13.46 de que a view nula explica a falta de sombra. *Limite da medida:* o contador é por segundo e
  arredonda para zero; não diz se houve 0 ou alguns eventos na partida.
- **A política fica como está** (padrão `null`, `bind` selecionável): não há evidência para mudar o padrão nem para
  removê-la; decide-se depois que as sombras aparecerem por outro caminho.
- **O que continua recusado em toda partida** (contado nesta): 15 pipelines gráficos por `Phi` (B3); `ISBERD` de
  geometria em 2 chaves (`0x115b4b3c00`, `0x1148c92100`; B4); computes com "native barrier cancellation exit path" em
  2 chaves (`0x114996d600`, `0x114992d600`), 1.024 dispatches recusados nesta partida curta e 5.120 na de S13.46.
  **A condição de S15.11 para o B2b voltar à fila está cumprida:** as recusas por segundo caem nas chaves da forma 1.

### S13.50 Parecer do diff de S13.47 sobre `1cb859b` (revisor, 2026-11-12)

**Veredito: aprovado. [B] abertos: nenhum.** Peças: `88ccf5f`, `b9867e4`, contra S13.47 e relato S13.48.

**Verificado por leitura:** os motivos são contados na escolha feita por `make_sampled`, sob `BackStats::Enabled`,
com contador próprio para `UseColorUnderDepth`; `Use` e `NullEmpty` não contam como erro. A chave dos avisos inclui
escolha, formato, tipo e profundidade; a lista guarda até 32, repetições não avisam, a primeira combinação nova após
o teto emite a linha do limite, as seguintes ficam silenciosas. O caso de contagem fixa cobre os campos e a borda
sem depender de um laço que possa nunca terminar sob mutação.

A projeção L4 lê a quinta entrada, `bind` é experimental com nota explícita, `null` continua padrão compatível;
entrada inválida segue o erro do registro. O valor efetivo sai pela infraestrutura existente. A seleção nova só
age sob `desc.buffer_source.enabled`, em view de cor não inteira, não vazia, com handle do tipo e descritor de
profundidade. Stencil, combinado, sem aspecto, inteiro e sem handle conservam o nulo; fora do caminho em buffer o
bind não mudou. O modo mantém a view existente e usa o mesmo `Sampler::HandleFor`; não altera tipo SPIR-V ou sampler.

O relaxamento de comparação de cor é deliberado e identificável pela política/log/contador, como pedido. A rodada
S13.49 não demonstra benefício de imagem e não autoriza mudar o padrão. Isso não impede manter o experimento
selecionável. `null` restaura o comportamento anterior; o mecanismo exato de comparação no shader continua ausente,
portanto a frase “volta ao exato com null” de S13.48 deve ser entendida como volta ao comportamento anterior seguro,
não como prova de equivalência ao console. Evidência, risco Vulkan, alternativa, seleção e critério de retirada
estão declarados em S13.47/48; o resultado negativo da rodada está preservado em S13.49.

- **[D] S13d-D8 — zero por segundo não prova ausência de uso nem sua frequência de amostragem.** Os contadores são
  por construção de `SampledImage` (par distinto no compacto), não por acesso do shader; o reuso de descritores
  pode evitar nova construção. O arredondamento de taxa ainda oculta poucos eventos. A ausência de avisos também
  não conta todos os usos, pois o estado de avisos é estático. Se a decisão futura precisar distinguir nunca ocorreu
  de ocorreu pouco, publicar totais brutos por sessão/construção, com esse denominador explícito. A afirmação de que
  é raro na partida é hipótese compatível com a taxa, não medida do número de amostragens.

**Rodou:** só leitura de diff, política/projeção, seleção/consumidores, testes/runners e registros; `git diff --check`.
**Conferido sem repetir:** área 2 casos / 1.340 asserções; mutações de view 17 (13+4), controle 0/2; policy 46/403,
49/49 mutações; msvc-check 7/7, 0 achados. Rodada S13.49 considerada pelo relato/registro, não reanalisada.
**Não rodou:** harnesses/mutações relatados, novo build, MSVC ou jogo; helper e BackStats sem compilação nesta revisão.
**Fora do diff:** nenhum bloqueante. Custo da busca limitada persiste mesmo sem estatísticas, conforme o relato;
não foi demonstrado custo zero. O padrão fica `null`, com `bind` como experimento.

## S14. Recusas do dump do Ocarina de 2026-11-12 (planejador, 2026-11-12; leitura sobre `4aeb944f`, nada implementado)

**Evidência:** `dump_jogos_11-11.zip` (sha256 `d337618f…`), guardado **só como zip** em `tools/native-lowering-diff/corpus/dump_jogos_11-11.zip`
(12 MB; nada descompactado no git). Para rodar a ferramenta, descompacte numa pasta fora do repositório e passe a pasta ao `run.sh`. O zip tem 2050 arquivos: 2009 do Ocarina, 18 do Kirby
Air Riders, 23 do `0400d4201c6ea000`. **Medido** (uma execução de `tools/native-lowering-diff/drv.cpp`, só o nosso tradutor, sem referência):
dos 59 programas recusados, **2 passam** (os dois do Kirby, famílias do S12) e **57 do Ocarina continuam recusados**. O `dump_guest_shaders`
guarda só a **primeira** recusa de cada programa: consertar uma família pode mostrar a seguinte no mesmo programa (como no S10.2).
Os 465 `brx_stage4` e os 9 `stage0` são programas **aceitos** com desvio indireto; não são lacuna.

| Recusa (nossa mensagem) | Programas | Palavra na recusa | O que é | Estado / leitura |
| --- | --- | --- | --- | --- |
| `native swizzled add mode` | **27** | `FSWZADD` `0x822`, `words[1]=0xeb` nos 27 | só `0x5a` e `0x66` são aceitos (`lower_to_maxwell.h` `case 0x822`; `ops_float.cpp` `Visitor::FSWZADD`) | **verificado** que 0xeb é a única forma nova. Lanes (2 bits, lane 0 primeiro) = 3,2,2,3. Com a numeração do NAK (Add 0, SubLeft 1, SubRight 2, MoveLeft 3): MoveLeft, SubRight, SubRight, MoveLeft. **Hipótese:** o truque atual (`~subop` vira o byte do Maxwell) não vale para 0 e 3: o LUT do SPIR-V (`spirv_emit_context.cpp`, `fswzadd_lut_a/b`) só expressa `-a-b`, `a-b`, `-a+b`, `-b`, e o `MoveLeft` (`a`) não está nele. Precisa derivar a semântica por lane de duas fontes (NAK e o Eglantine/Lichii) antes de generalizar, com teste de valor que distinga a e b; nada de oráculo copiado do lowering |
| `native barrier cancellation exit path` | 13 | `BREAK` `0x942`, `00010942 00000000 03800000`, predicado 0, token 1, sem condição | `prove_exit_path` não prova o caminho de saída; as outras formas de cancelamento passam | já no S12 como "pede desenho próprio" (critério 2 do S10.2). Mesma forma em 13 programas |
| `native register shadowing mode` | 8 | `AST` `0x322`, fonte R232 (4 e 2 componentes) e R244 (4) | `PrepareRegisterPressure` (`register_pressure.h`) **não tem o `0x322` na tabela** (cai no `default`, `valid = false`): ALD está (S9 família 3), AST não | **verificado** por leitura. Fonte acima da reserva (R232+) em `AST`. Mudança localizada: entrar com o `0x322` na tabela (fonte em `Bits(32,8)`, `componentes = Bits(74,2)+1`), respeitando S9-B1 (quarteto cruzando a fronteira recusa) |
| `native geometry ISBERD mode` | 6 | `ISBERD` `0x923`, `ff0?7923 00000000 00007800` (destino R1, R4, R16) | `Bits(75,5)` = 0xf: forma de task/mesh; só a de geometria é lowered | S12 "fora, pede desenho próprio" |
| `native shared increment mode` | 3 | `ATOMS.POPC.INC` `0xf8c`, `0aff7f8c 00000400 0d00003f` (R10 ou R11) | o caso exige `words[1] == 0`; aqui o offset imediato (`Bits(40,24)`) é **4** | **verificado**: só o offset difere do que já é aceito. **Hipótese:** o `0x38c` já leva `offset >> 2` ao `ATOMS` do Maxwell; a mesma coisa aqui cobre os 3, com offset alinhado e fora disso recusa. Teste de valor com offset diferente de 0 |

**O que falta, em ordem de custo (sugestão, não decisão):** (1) `ATOMS.POPC` com offset (mecânica pequena, 3 programas); (2) `AST` na tabela de
pressão (localizada, 8); (3) `FSWZADD` `0xeb` (27, o maior ganho, mas pede a semântica por lane derivada antes); (4) `0x942` e ISBERD task/mesh
(desenho próprio, 13 e 6). Nenhum entra sem os critérios do S10.2: um commit por família, teste com a palavra real, mutação, `native-lowering-diff`
contra Eglantine e Lichii sobre o corpus do zip e `ir_suite.sh` caso a caso.

**Não rodei:** referências (Eglantine, Lichii) sobre o corpus, `ir_suite.sh`, jogo. **Retirada:** nenhuma. **Cai se:** a rodada no Windows mostrar que
o `FSWZADD` `0xeb` não é o que trava as cenas (o contador por programa é só a primeira recusa).

## S15. Plano de implementação das famílias que faltam no Ocarina (planejador, 2026-11-12; sobre `8d1e538`)

Junta três fontes: o dump de S14 (primeira recusa de cada programa), o log da partida `220051` (o que pesa em jogo,
`gpu-contract-inventory.md` 7.10.33) e a leitura do Fritchii `fritchii-v5.8.4` por subagente (grau: **relato**, salvo
onde diz "conferido"). O S13d (as sombras, S13.43) já está com o codador e fica fora desta lista.

| Família | No dump (programas) | No log `220051` (~100 s) | Onde recusa (nosso) | O que o Fritchii faz (relato) |
| --- | --- | --- | --- | --- |
| `FSWZADD` `0xeb` | 27 | 9 linhas | `frontend/ampere/lower_to_maxwell.h`, `case 0x822`: só `0x66` e `0x5a` (conferido); `ops_float.cpp`, `Visitor::FSWZADD` | aceita qualquer byte, troca os códigos 1 e 2 e usa a mesma tabela de sinais que a nossa (`e52e389b5`) |
| `BREAK` `0x942` | 13 | 24 linhas; **166 a 183 dispatches de compute recusados por segundo** | `lower_to_maxwell.h`, `case 0x942`: nem `prove_linear_exit` nem `prove_exit_path` fecham | não emite nada (no-op), sem prova |
| `AST` `0x322` | 8 | não aparece (escondida atrás de outra recusa?) | `register_pressure.h`, `PrepareRegisterPressure`: `0x322` fora da tabela | não lido |
| `ISBERD` task/mesh | 6 | 47 linhas | `lower_to_maxwell.h`, `case 0x923`: só a forma de geometria | pseudo-op `0xefc0` e estágios `Task`/`Mesh` inteiros, em ~20 arquivos (`eb02d1dd5`) |
| `ATOMS.POPC.INC` com offset | 3 | não aparece | `lower_to_maxwell.h`, `case 0xf8c`: exige `words[1] == 0` | não lido |
| Handle por `Phi` não recuperado | — (é recusa de pipeline) | 11 recusas, 11 combinações | `ir_opt/texture_pass.cpp`, `MakeInst`; `ir_opt/buffer_texture.h`, `Tracker` | `ResolveConditionalPhi` (exato num diamante) e `BuildHandleProgram` (escolhe uma entrada: aproximação) |

**Ordem e o motivo.** Imagem errada vem antes de velocidade (`AGENTS.md` 1), e o dump só mostra a primeira recusa de cada
programa: depois de cada família, rodar de novo `tools/native-lowering-diff/drv.cpp` sobre o zip e atualizar esta tabela.

1. **Lote A, direto ao codador, classe localizada por família, um commit cada, pelos critérios do S10.2** (teste com a
   palavra real, mutação, `native-lowering-diff` contra Eglantine e Lichii sobre o zip, `ir_suite.sh` caso a caso):
   - **A1, `ATOMS.POPC.INC` com offset (3 programas):** aceitar offset imediato alinhado, como o `case 0x38c` já faz
     (`offset >> 2`); desalinhado continua recusa. Teste de valor com offset diferente de zero.
   - **A2, `AST` `0x322` na tabela de pressão (8 programas):** entrada em `PrepareRegisterPressure` (fonte em
     `Bits(32,8)`, componentes `Bits(74,2)+1`), respeitando S9-B1 (quarteto que cruza a fronteira da reserva recusa).
   Vão **depois do S13d e antes** do delta de D2 e da janela do FrameStats.
2. **B1, `FSWZADD` `0xeb` (27 programas, o maior grupo; desenho curto antes).** A tabela do backend
   (`backend/spirv/spirv_emit_context.cpp`, `fswzadd_lut_a` e `fswzadd_lut_b`, conferida) só expressa `-a-b`, `a-b`,
   `-a+b` e `-b`. A forma nova tem lanes 3, 2, 2, 3; se a numeração for a do NAK (0 soma, 1 e 2 subtrações, 3 passa
   `a`), os códigos 0 e 3 **não cabem** na tabela, e o truque atual (`~subop` vira o byte do Maxwell) dá resultado
   errado para eles. O fork troca bits e usa a mesma tabela: **não é prova de correção**. Passos do desenho:
   (a) fixar a semântica por lane com duas fontes independentes (o NAK do Mesa e o Eglantine ou Lichii), escrita no
   doc; (b) decidir o caminho: tabela própria de quatro operações para o caso nativo, em vez do byte do Maxwell;
   (c) teste de valor que distinga `a` de `b` em cada lane e nos quatro códigos; (d) os dois casos já aceitos
   (`0x66`, `0x5a`) têm de dar o mesmo valor de hoje.
3. **B2, `BREAK` `0x942` (13 programas; desenho próprio, já pedido em S12).** Sobe de prioridade por uma **hipótese a
   conferir**: esses computes falham ~170 vezes por segundo, e as sombras (forma A) leem listas de um buffer que um
   compute preenche. Se for esse o compute, o S13d sozinho não mostra sombra. Primeiro passo, sem desenho: instrumentar
   a prova num build local (ou no `drv.cpp`) para dizer **qual ramo falha** nos 13 e se é a mesma forma
   (`@P0 BREAK`, token 1, sem condição). O no-op do fork não se porta (S10.2: decisão já tomada); a saída é estender
   `prove_exit_path` para a forma encontrada, com os testes da família (`native_shader.cpp`, casos de barreira).
4. **B3, handle por `Phi` (11 recusas).** Sem a forma, não desenhar: rodar `tools/native-texture-handle-probe` no dump
   e dizer o que é a entrada do `Phi` que não é carga de tabela ("0 references, 1 recovered origins": uma entrada é
   origem, a outra não é origem nem aresta excluível). Se for diamante com condição conhecida, o `ResolveConditionalPhi`
   do fork é a referência; escolher uma entrada, como o `BuildHandleProgram` de lá, seria mitigação declarada.
5. **B4, `ISBERD` de task/mesh (6 programas, 47 linhas no log).** É o maior: pede estágios `Task` e `Mesh` no tradutor,
   no backend SPIR-V e no cache de pipelines (o fork mexe em ~20 arquivos). Fica por último, com desenho próprio e
   porte próprio; antes dele, saber **o que esses programas desenham** (se é geometria visível da cena ou efeito).

**O que a rodada do Windows deve dizer depois de cada passo:** a linha de recusas por classe no fim da partida (D2), as
linhas `Native graphics shader rejected` e `Native compute shader rejected` por mensagem, os draws e dispatches recusados
por segundo, e a imagem contra a captura do Fritchii.

**Não verifiquei:** o comportamento do Eglantine e do Lichii nessas famílias; a semântica real das lanes do `FSWZADD`;
qual ramo da prova do `0x942` falha; se o compute recusado é o das listas de luz. Tudo isso está nos passos acima.

### S15.1 Relato: lote A, `ATOMS.POPC.INC` com offset (A1) e `AST` na tabela de pressão (A2) (codador, 2026-11-12; `8b85993..1f3d433`)

Dois commits, um por família, pelos critérios do S10.2.

**A1, `ccb27b3` (`lower_to_maxwell.h`, `case 0xf8c`).** Palavra real: `0aff7f8c 00000400 0d00003f` (`ATOMS.POPC.INC [R10 + 4]`,
sem `stride`). O offset imediato (`Bits(40,24)`) vai ao `ATOMS` do Maxwell como `offset >> 2` nos bits 30..51, como no
`case 0x38c` (verificado: `atomic_operations_shared_memory.cpp` lê `BitField<30, 22>` e multiplica por 4). Igual ao vizinho,
só sem escala de endereço: offset com `stride`, ou desalinhado, continua "native shared increment mode" (o `0x38c` também só
aceita `stride` 0; decidir a ordem escala-depois-offset seria semântica que os vizinhos não têm). O byte baixo da segunda
palavra (fonte) continua exigido zero.

**A2, `1f3d433` (`register_pressure.h`, `PrepareRegisterPressure`).** Palavras reais: `ff007322 000070e8 00000cff`
(`a[0x70]` de R232, 4 componentes), `ff007322 000070f4 00000cff` (de R244, 4), `ff007322 000100e8 000004ff` e
`ff007322 0000f0e8 000004ff` (de R232, 2), vértice RZ. A entrada lê os campos que o lowering usa (`case 0x322`): dado em 32
com `Bits(74,2)+1` componentes, `Ra` em 24 (tem de ser RZ), vértice em 64. O S9-B1 (quarteto que cruza a fronteira da
reserva) vale para o `AST` pela mesma checagem comum (verificado no teste: R230..R233 recusa).

**Testes (`native_shader.cpp`):** `Native shared increment keeps an aligned immediate offset and refuses the others` (valor
na memória compartilhada, com as palavras ao redor semeadas; recusa de desalinhado e de offset com `stride`) e `Native
attribute stores shadow source registers above the reserve` (as quatro palavras reais, com um `UIMAD UR16` antes, que baixa a
reserva para R200 como nos programas do jogo: o valor guardado tem de ser o do banco de sombra; sem o prefixo o R232 nem passa
pela sombra e o caso não pegaria a falta da correção).

**Verificação:**
- Mutações, `tools/native-shader-harness/s15_mutants.py` (novo, no molde do `s12_mutants.py`): A1 5 de 5, controle 0 de 2; A2 4
  de 4, controle 0 de 2; todas por asserção.
- `[native-shader]` caso a caso contra a base `c392820`: 399 casos com o mesmo código de saída, mais os 2 novos passando.
- `tools/native-shader-harness/run.sh`: 3 casos / 61 asserções. `msvc-check c392820`: 3 arquivos, 3 verificados, 0 achados.
- `tools/native-lowering-diff/drv.cpp`, só o nosso tradutor, sobre o zip de S14 (59 programas recusados):

  | Recusa | Antes (S14) | Depois do lote A |
  | --- | --- | --- |
  | `native swizzled add mode` | 27 | 27 |
  | `native barrier cancellation exit path` | 13 | 13 |
  | `native register shadowing mode` | 8 | 0 |
  | `native geometry ISBERD mode` | 6 | 6 |
  | `native shared increment mode` | 3 | 0 |
  | aceitos inteiros | 2 | 13 |

  Os 11 programas do lote A passam **inteiros** (nenhuma recusa seguinte apareceu neles).

**Não rodou:** a comparação com o Eglantine e o Lichii (`run.sh` da ferramenta): o classificador da sessão recusou compilar e
executar o código baixado dos forks; só o lado nosso rodou. Jogo (Windows).

**Só o Windows confirma:** que as linhas `Native graphics shader rejected` e `Native compute shader rejected` com essas duas
mensagens somem da partida do Ocarina.

```text
Item: S15 lote A. Commits: `8b85993..1f3d433` (2 commits). Relato: `native-shader-gaps.md` S15.1.
Harnesses: [native-shader] caso a caso igual à base mais 2 novos; run.sh 3 casos / 61 asserções.
Mutações: A1 5/5, A2 4/4 (controle 0/2 cada), por asserção.
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: nenhum.
Só o Windows confirma: as duas mensagens somem da partida do Ocarina.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (tradução).
Lacunas locais decididas: offset com stride recusado (como o 0x38c); s15_mutants.py novo.
Parei por: fim da entrega.
```

### S15.2 B1, `FSWZADD` `0xeb`: o que as fontes dizem e o conflito que falta resolver (planejador, 2026-11-12; pré-desenho; sobre `d0c4867`)

Lido pelo planejador no `dev` e no Eglantine (`origin/nx2`, `frontend/ampere/lower_to_maxwell.h`, `case 0x822`). O código
do NAK (Mesa) **não foi alcançado desta sessão** (o GitLab do freedesktop é recusado pelo proxy e o espelho no GitHub não
respondeu): a segunda fonte independente continua faltando.

**Fatos conferidos.**
- **O nosso backend** (`backend/spirv/emit_spirv_warp.cpp`, `EmitFSwizzleAdd`; tabela em `spirv_emit_context.cpp`): o
  código de cada lane (2 bits do byte, lane = id da thread no quad, lane 0 nos bits baixos) escolhe um par de
  multiplicadores: **0: `-a-b`; 1: `a-b`; 2: `-a+b`; 3: `-b`**. É a tabela herdada do yuzu para o `FSWZADD` do Maxwell.
- **O nosso lowering nativo** (`lower_to_maxwell.h`, `case 0x822`, e `ops_float.cpp`, `Visitor::FSWZADD`): o byte do
  Maxwell é o **complemento** do byte nativo (`0x66` → `0x99`, `0x5a` → `0xa5`). Em códigos de lane: nativo 1 ↔ 2 e
  nativo 0 ↔ 3.
- **O lowering do Eglantine:** aceita qualquer byte e **troca só 1 ↔ 2** (`((s & 0x55) << 1) | ((s & 0xaa) >> 1)`);
  0 e 3 ficam como estão. O comentário de lá dá a semântica nativa por lane como "0 = a+b, 1 = a-b, 2 = b-a, 3 = b
  (nvdisasm PP/PN/NP/ZP)" e diz que no Maxwell 1 e 2 são ao contrário.
- **Consequência:** para os bytes que só usam os códigos 1 e 2 (`0x66`, `0x5a`), complemento e troca dão **o mesmo
  byte**: os dois lowerings concordam, e é só isso que os nossos testes cobrem. Para a forma nova (`0xeb`, lanes
  3, 2, 2, 3) eles **divergem**: o complemento manda o nativo 3 para o código 0 (`-a-b`); a troca o mantém em 3 (`-b`).
- **A tabela não bate com a semântica do comentário:** pelo comentário, nativo 3 é `+b` e nativo 0 é `+a+b`; a tabela só
  tem `-b` e `-a-b`. Para 1 e 2 a troca de sinal equivale a trocar as lanes de lugar, e as derivadas saem certas; para
  0 e 3 o sinal é o resultado. **Nenhum dos dois lowerings, com a tabela de hoje, produz `+b` ou `+a+b`.**

**O que falta decidir (não desenhar antes):**
1. A semântica nativa dos códigos 0 e 3, por uma segunda fonte: `FSwzAddOp` e a codificação do `OpFSwzAdd` no NAK
   (`src/nouveau/compiler/nak/ir.rs` e `sm70_encode.rs` do Mesa). Quem tiver rede lê e cita o arquivo e a versão.
2. Uma prova por uso: nos 27 programas do dump, o que consome o resultado do `0xeb` (por exemplo, um valor de vizinho
   reconstruído a partir da própria lane) fixa o sinal sem depender de comentário de fork.
3. Com isso, o caminho: o caso nativo ganha a sua própria operação com a tabela de quatro pares pela semântica nativa
   (`+a+b`, `a-b`, `b-a`, `+b`, se a leitura do Eglantine se confirmar), sem passar pelo byte do Maxwell; o `FSWZADD`
   do Maxwell e a sua tabela **não mudam** (jogos do Switch 1 dependem dela).
4. Testes de valor que distingam `a` de `b` e o sinal em cada um dos quatro códigos e em cada lane, com o valor esperado
   escrito a partir da semântica decidida em 1 e 2 (não copiado do lowering); `0x66` e `0x5a` continuam dando o que dão.

### S15.3 B2, `BREAK` `0x942`: por que as duas provas falham nos 13 programas (planejador, 2026-11-12; pré-desenho; sobre `93ee077`)

Investigação por subagente, com o `tools/native-lowering-diff/drv.cpp` sobre o dump e cópias instrumentadas do cabeçalho
fora do repositório (nada commitado; árvore conferida limpa). Grau: **relato de execução do subagente**; o planejador não
repetiu. Linhas de `frontend/ampere/lower_to_maxwell.h` valem em `93ee077`.

**Os 13 não têm a mesma forma.** Todos têm `@P0 BREAK B1` (`00010942 00000000 03800000`), mas o que vem depois difere:

| Forma | Programas | O que vem depois do `BREAK` | Onde a prova cai |
| --- | --- | --- | --- |
| 2 | 4 (`11615dcc00`, `1161ddcc00`, `11c95b5000`, `11c9bb5000`) | ~20 instruções de dados com o mesmo guard `@P0` (MOV `0x202` e um `0x802`) e então `@P0 BRA` para o `BSYNC` externo | `prove_exit_path` exige `BRA` logo depois do `BREAK` (~l.3933); `prove_linear_exit` só pula **uma** MOV, e `0x802` não está na lista dela |
| 1 | 9 (`114992d600`, `1149d2d600`, `114a52d600`, `1149d3c300`, `114a53c300`, `1149d6d600`, `114a56d600`, `1149d7d000`, `114a57d000`) | `@!P0 BRA` para o join interno, comparações, desvios, e adiante um **`@P0 EXIT` condicional** (`0x94d`) | `prove_linear_exit` não acha o `BRA` incondicional que o split exige (~l.4050); a busca de `prove_exit_path` devolve falso ao encontrar qualquer `EXIT` (~l.4001), mesmo o condicional, que o lowering de `EXIT` sabe emitir |

**Protótipo (fora do repositório, só para medir alcance, não é implementação):**
- **(a)** em `prove_linear_exit`, pular uma **sequência** de instruções de dados com o guard do `BREAK` (no protótipo, só
  MOV `0x202`, `0x224`, `0x424`, `0x802`, sem escrita de predicado) antes do `BRA` de saída: **os 4 programas da forma 2
  passam inteiros** pelo lowering.
- **(b)** em `prove_exit_path`, tratar o `EXIT` **condicional** sem modo especial como "o ramo tomado termina, o não
  tomado continua": o primeiro `BREAK` da forma 1 passa.
- **(a) e (b) juntos não fecham a forma 1:** os 9 passam a recusar em `BREAK`s posteriores, com outras variantes (por
  exemplo `@!P5 BREAK; @!P5 FMUL imediato (0x820); @!P5 BRA`, que pede aceitar qualquer instrução de dados com o mesmo
  guard, não só MOV). Não se sabe quantas variantes faltam.

**O que qualquer extensão tem de continuar recusando** (do relato, a conferir no desenho): instrução de controle no meio
da sequência; guard diferente do do `BREAK`; instrução que escreva predicado (mudaria o guard do `BRA`); `BRA` de saída
com guard ou condição diferente; destino fora de [fim dos escopos internos, `BSYNC` externo]; `EXIT` incondicional com
barreira aberta; `EXIT` com modo especial; `0x944`, `0x949`, `0x958`, `0x950`, `0x948`.

**Como isso vira trabalho:**
- **B2a (desenho curto, pequeno): a extensão (a) generalizada** para "sequência de instruções de dados sem escrita de
  predicado, com o guard do `BREAK`". Fecha a forma 2 (4 programas) e uma das variantes da forma 1. Os casos novos ficam
  junto de "Native split cancellation proves a forward cleanup after intervening data" (`native_shader.cpp`).
- **B2b (desenho próprio): `EXIT` condicional na busca** e as variantes seguintes da forma 1. É iterativo: cada `BREAK`
  aceito pode revelar o próximo. Antes de desenhar, rodar o protótipo até o fim num programa da forma 1 e **listar todas
  as variantes**, para desenhar uma regra só.
- **O que não se sabe:** se "passa pelo lowering" é tradução correta (não rodou a suíte de IR nem mutações); o que esses
  programas fazem (1.835 a 2.694 instruções; a forma 2 tem opcodes `0xb60`/`0xb66`, que parecem de textura, não
  conferido); **se são os computes recusados ~170 vezes por segundo no log** e se algum preenche as listas que as
  sombras leem (a hipótese de S15, item 3, continua sem confirmação).

### S15.4 B1, `FSWZADD` `0xeb`: semântica resolvida pelo NAK e desenho curto (planejador, 2026-11-12; rascunho para revisão; sobre `31acae0`)

**Segunda fonte, lida.** Mesa, `src/nouveau/compiler/nak/`, pelo espelho `chaotic-cx/mesa-mirror` no GitHub (`main` em
2026-11-12; o GitLab do freedesktop continua recusado pelo proxy; o SHA do espelho não foi obtido):
- `ir.rs`, `FSwzAddOp`: `Add`, `SubRight` (imprime `subr`), `SubLeft` (imprime `sub`), `MoveLeft` (imprime `mov2`).
- `sm70_encode.rs`, `impl SM70Op for OpFSwzAdd`: opcode `0x822`; códigos `Add = 0`, `SubLeft = 1`, `SubRight = 2`,
  `MoveLeft = 3`; a operação da **lane i fica nos bits `(3 - i) * 2`** do byte (lane 0 nos bits altos).
- `sm50.rs`, `impl SM50Op for OpFSwzAdd` (Maxwell, `0x50f8`): os **mesmos códigos**, com a lane i nos bits `28 + 2i`
  (lane 0 nos bits baixos).
- `from_nir.rs`, `ddx`: `srcs = [vizinho pelo SHFL, x]`, `ops = [SubLeft, SubRight, SubLeft, SubRight]`. Na lane 0 a
  derivada é `x1 - x0 = srcs[0] - srcs[1]`, logo **`SubLeft` é `a - b` e `SubRight` é `b - a`**. O byte nativo sai
  `0x66` e o do Maxwell `0x99`; para `ddy`, `0x5a` e `0xa5`: os valores que o nosso lowering já usa.

**O que isso decide** (grau por linha):
1. *Verificado em duas fontes (NAK e o comentário do Eglantine):* nativo `0 = a + b`, `1 = a - b`, `2 = b - a`.
2. *Verificado no Eglantine, coerente com o NAK:* nativo `3 = b`. O NAK chama de "move" (`mov2`), sem dizer o sinal por
   extenso; um "move" negado não teria esse nome, e o Eglantine cita a saída do `nvdisasm` (`ZP`). **O que derrubaria:**
   uma leitura do `nvdisasm` ou do hardware que mostre `-b`.
3. *Verificado no NAK:* do byte nativo para o do Maxwell **os códigos não mudam; muda a ordem das lanes** (os pares de
   2 bits são invertidos de posição). O "complemento" do nosso lowering e a "troca 1 ↔ 2" do Eglantine são coincidências
   que dão o byte certo só em `0x66` e `0x5a`. **Retirada** a descrição "o byte do Maxwell é o complemento" (S15.2 e os
   comentários de `lower_to_maxwell.h` e `ops_float.cpp`).
4. *Consequência para `0xeb`* (`11 10 10 11`, palíndromo em pares: a ordem das lanes não importa): **lanes 0 e 3
   recebem `b`; lanes 1 e 2 recebem `b - a`.** As duas fontes concordam nisso sem depender do item 3.
5. *A tabela do nosso backend* (`0: -a-b`, `3: -b`) tem os sinais dos códigos 0 e 3 ao contrário do NAK para o próprio
   Maxwell. Nenhum programa aceito hoje usa esses códigos pelo caminho nativo (só `0x99`/`0xa5` saem do lowering). Para
   jogos do Switch 1 é um defeito **só deduzido**, sem ocorrência: entra em `handoff-planner.md` 6, não neste item.

**Mecanismo (sem opcode novo, sem mexer na tabela nem no backend).** Com a tabela de hoje, `0xeb` sai exato em duas
operações: um `FSwizzleAdd` com o byte **`0xd7`** (lanes 0 e 3 no código 3, `-b`; lanes 1 e 2 no código 1, `a - b`),
seguido da **negação** do resultado: `-(-b) = b` e `-(a - b) = b - a`.
- `lower_to_maxwell.h`, `case 0x822`: `0xeb` passa a ser aceito e emite o `0x50f8` com `0xd7` no destino e, em seguida,
  a negação do destino sobre ele mesmo, **as duas instruções com o predicado da original**. A segunda só lê o destino,
  então destino igual a uma das fontes não pede registrador de rascunho. A forma da negação é a que o arquivo já usa
  (lacuna local do codador, dita na entrega).
- `ops_float.cpp`, `Visitor::FSWZADD`: `0xeb` aceito; `F(dest, FPNeg(FSwizzleAdd(a, b, 0xd7)))`.
- Os comentários dos dois lugares passam a dizer a regra do item 3 e a citar esta seção e os arquivos do NAK.
- **Qualquer outro byte continua recusado pelo nome de hoje.** A regra geral (inverter os pares) só entra quando um
  programa real pedir outro byte, porque os códigos 0 e 3 dependem do sinal da tabela.

**O que não muda:** `0x66` e `0x5a` (mesmas instruções emitidas, bit a bit); o `FSWZADD` do Maxwell, a tabela e
`EmitFSwizzleAdd`; os folds de `constant_propagation_pass.cpp` (só casam `0x99` e `0xa5`; o `0xd7` passa por eles sem
casar, e a negação fica entre ele e um consumidor de gradiente). `NATIVE_TRANSLATOR_SALT` **não sobe**: só programas
antes recusados mudam, e recusa não vai para o cache (`vk_pipeline_cache.cpp`, falha de `CreateGraphicsPipeline` não é
serializada, lido em 7.10.31).

**Limites declarados.**
- *Zero com sinal:* onde `a == b`, o hardware dá `+0` e a forma negada dá `-0`. Só difere para quem lê o bit de sinal.
- *`a` não finito nas lanes 0 e 3:* a tabela calcula `0 * a + (-1) * b`; com `a` infinito ou NaN sai NaN, e o hardware
  daria `b`. É propriedade da tabela herdada, não da negação. **Hipótese:** não ocorre nos 27 programas (não se sabe o
  que `a` carrega). O que derrubaria: imagem com artefato de NaN num passe que use esses programas; o destino então é
  uma operação nativa própria com seleção por lane no backend (S15.2, item 3).
- *Custo:* uma multiplicação por `-1` a mais por uso, em programas que hoje não rodam. Sem A/B próprio; entra na próxima
  medida do Ocarina.

**Testes (5.3; valor esperado escrito a partir dos itens 1, 2 e 4, não copiado do lowering).**
- **T1, valor por lane** (ampliar o caso "Native quad butterfly and swizzled add retain horizontal and vertical
  differences" de `native_shader.cpp`, ou um irmão dele, pela `ir_suite.sh`): `a` e `b` distintos entre si e por lane,
  byte `0xeb`, 32 lanes: lanes com `id & 3` em `{0, 3}` dão exatamente `b`; em `{1, 2}`, `b - a`. Tem de falhar com o
  byte `0xd7` sem a negação, com `0x14` (o complemento) e com a negação sem trocar o byte.
- **T2, lowering puro** (`[red-type]`, `native-shader-harness`): `0xeb` emite as duas instruções, com o predicado nas
  duas (caso com predicado diferente de "sempre") e com destino igual à fonte `a`; `0x66` e `0x5a` emitem exatamente o
  de hoje; um byte fora dos três (por exemplo `0x00`) continua recusado com a mesma mensagem.
- **T3, dump:** `drv.cpp` sobre `dump_jogos_11-11.zip`: os 27 programas do grupo `FSWZADD` deixam de parar em "native
  swizzled add mode"; a entrega diz em que cada um para depois, se parar (contagem por motivo).
- `tools/msvc-check` sobre a entrega. Windows: Ocarina, cena 3D; a linha de recusas do log perde o grupo; imagem
  comparada com a de hoje (não se sabe ainda que passe esses programas desenham: a entrega do T3 e a rodada dizem).

**Classe:** localizada (geração de código de uma família hoje recusada, sem contrato, thread nem dono). Passa por uma
rodada de revisão por ser tradutor de shader (seção 2, "desenho antes do codador").

### S15.5 B2a, `BREAK` `0x942` seguido de uma sequência de moves: desenho curto (planejador, 2026-11-12; rascunho para revisão; sobre `3f9125d`)

**Problema** (S15.3, forma 2; grau: relato do subagente, mais a leitura do planejador de `lower_to_maxwell.h`,
`case 0x942`, em `3f9125d`). Quatro programas do dump (`11615dcc00`, `1161ddcc00`, `11c95b5000`, `11c9bb5000`) têm
`@P0 BREAK B1`, ~20 instruções de dados com o mesmo guard e só então o `@P0 BRA` de saída. `prove_linear_exit` aceita
**no máximo uma** instrução entre o `BREAK` e o `BRA` (`0x202`, `0x224` ou `0x424` em forma fixa) e não conhece o
`0x802`; `prove_exit_path` exige o `BRA` logo depois do `BREAK`. Recusa: "native barrier cancellation exit path".

**Por que a extensão é segura** (verificado na leitura): a prova só **libera** o `BREAK` (que não emite nada: o `SYNC`
externo descarta o token interno); as instruções seguintes são traduzidas pelos próprios `case`, com o próprio
predicado. O que a prova precisa garantir sobre o trecho entre o `BREAK` e o `BRA` é que (1) ninguém desvia nem sai no
meio e (2) o predicado do guard não muda, para que o `BRA` seja tomado exatamente pelas lanes que tomaram o `BREAK`.
Uma instrução da lista abaixo não é de controle e não escreve predicado, e isso vale para uma ou para várias.

**Mecanismo.** Em `prove_linear_exit`, o `if` que pula uma instrução vira um laço que pula **uma sequência**, enquanto
a instrução for uma destas, **com o guard igual ao do `BREAK`**:

| Opcode | Forma exigida (a de hoje, onde já existe) |
| --- | --- |
| `0x202` MOV de registrador | `words[2] == 0xf00` |
| `0x802` MOV imediato (**novo na lista**) | `words[2] == 0xf00` (mesma máscara do `0x202` em `ampere_isa_table.h`) |
| `0x224` IMAD como move | `Bits(24, 8) == 255`, `words[1] == 255`, `words[2] == 0x078e00ff` |
| `0x424` IMAD imediato como move | `Bits(24, 8) == 255`, `words[2] == 0x078e00ff` |

- **Limite:** 64 instruções; acima disso a prova devolve falso (recusa pelo nome de hoje).
- Instrução da lista com **guard diferente** (outro predicado, o negado, ou sem guard quando o `BREAK` tem) **não é
  pulada**: a sequência termina ali e o que segue tem de ser o `BRA` (ou o par do `split_exit`), como hoje; se não for,
  a prova cai. Opcode fora da lista, idem.
- Tudo depois da sequência fica **como está**: `split_exit`, o guard e a segunda condição do `BRA`, o intervalo do
  destino, `exclusive_cleanup`, a varredura até o join. `prove_exit_path` não muda.

**O que não muda.** Programa aceito hoje emite as mesmas instruções: as duas provas só decidem aceitar ou recusar e o
código depois delas é um só; uma sequência de comprimento 0 ou 1 das três formas antigas dá o resultado de hoje.
`NATIVE_TRANSLATOR_SALT` não sobe (só programas recusados mudam). Fora do escopo, de propósito: qualquer instrução de
dados que não seja move (o `0x820` da forma 1), o `EXIT` condicional e o resto de B2b.

**Testes (5.3).** Junto de "Native split cancellation proves a forward cleanup after intervening data"
(`native_shader.cpp`), no mesmo molde (lowering e execução do código emitido):
- **T1, aceita e executa:** `BREAK` com guard, sequência de quatro moves com o mesmo guard (um de cada opcode da
  tabela), `BRA` de saída: lowering aceito; na execução, as lanes do guard saem com os valores dos quatro moves e as
  outras não os recebem. Um irmão com `BREAK` sem guard (predicado 7) e moves sem guard.
- **T2, recusa** (cada um um `REQUIRE_FALSE` sobre o T1 com uma troca): um move do meio com guard negado; um com outro
  predicado; um sem guard; um `0x820` no meio; uma instrução que escreve predicado no meio (comparação inteira); um
  `0x947` no meio; um `0x202` com `words[2] != 0xf00`; 65 moves.
- **Mutações que têm de derrubar casos:** tirar a comparação do guard no laço; aceitar qualquer opcode no laço; tirar o
  limite; voltar ao `if` de uma instrução (derruba o T1).
- **T3, dump:** `drv.cpp` sobre `dump_jogos_11-11.zip`: os 4 programas da forma 2 passam do lowering; os 9 da forma 1
  continuam recusados pela mesma mensagem; a contagem dos outros grupos não muda. A entrega diz até onde cada um dos 4
  chega com as ferramentas da nuvem (lowering, IR), porque passar do lowering não prova tradução certa.
- `tools/msvc-check`. Windows: Ocarina, cena 3D; contagem de recusas por motivo e imagem (não se sabe o que esses
  programas desenham nem se são os computes recusados ~170 vezes por segundo: a rodada diz).

**Classe:** localizada (uma prova do lowering fica mais larga, numa lista fechada). **O que derrubaria:** um dos opcodes
da tabela escrever predicado ou desviar em alguma forma que as máscaras acima deixem passar (o revisor confere contra
`ampere_isa_table.h`).

### S15.6 Parecer dos desenhos B1 e B2a sobre `a4020c6` (revisor, 2026-11-12)

**Veredito: B1 bloqueado por S15-B1; B2a aprovado.** Alcance: S15.4 e S15.5. Nenhum diff de implementação
é aprovado aqui; S13d e Walk-B4/B5 continuam fora deste pedido.

**B1, semântica e mecanismo (verificado por leitura).** Conferidos os quatro arquivos do NAK em
`chaotic-cx/mesa-mirror`, SHA `79f24495b6723d299c9c3dc0713c8a243d304b3b` (ponta consultada nesta revisão):
`sm70_encode.rs`, `OpFSwzAdd`, põe os pares em `(3-i)*2`; `sm50.rs` mantém os códigos e põe em `28+i*2`.
`from_nir.rs`, ddx com `srcs=[vizinho,x]`, confirma SubLeft = a-b e SubRight = b-a; `ir.rs` chama o código 3
`mov2`. A leitura é compatível com a segunda fonte declarada, sem atribuir ao nome `mov2` uma prova de hardware
sobre NaNs/sinal. O SHA acima torna a consulta reproduzível, suprindo a referência móvel de S15.4.

Na tabela real de `spirv_emit_context.cpp`, `0xd7` escolhe `[3,1,1,3]`, logo a negação dá `[b,b-a,b-a,b]`
para valores finitos comuns. O backend extrai a lane dos bits baixos, como assumido; `0xeb` é palíndromo em pares.
Predicar ambas as instruções e negar só o destino conserva o alias destino/fonte. Os folds atuais não casam `0xd7`.
Com a e b não degenerados, T1 distingue as três alterações pedidas nos resultados esperados; o impedimento está no
executor que esse teste usa, não na escolha dos valores ou do byte.

- **[B] S15-B1 — o oráculo atual não executa o código 3 como o backend.** Em `native_shader.cpp`,
  `ExecuteNativeWarp`, caso `IR::Opcode::FSwizzleAdd` (linhas 394–400 nesta ponta), `ma=0` **e `mb=0`** para o
  código 3. Em `spirv_emit_context.cpp`, `fswzadd_lut_b[3]` é **-1**; `EmitFSwizzleAdd` multiplica e soma esses
  valores. Assim, nas lanes 0/3 de `0xd7`, o T1 desenhado calcula zero e a negação continua zero, em vez de b
  para b finito não nulo. Os testes antigos só usavam códigos 1/2 e não detectavam essa divergência.
  **Fecha quando:** incluir no desenho a correção do executor para reproduzir a tabela real, inclusive código 3,
  com caso independente da tradução nativa que discrimine `-b` de zero e mutação que restaure `mb=0` derrubada
  por asserção. T1 deve então passar com o mecanismo correto e falhar nas três alterações pedidas. Não ajustar
  o esperado de T1 ao executor errado. A correção do oráculo entra no alcance da implementação e de sua revisão.

- **[D] S15-D1 — os limites numéricos precisam acompanhar a alegação de exatidão.** A negação de a-b pode
  mudar zero com sinal quando a=b; nas lanes de move, b=+0 também pode virar -0 mesmo com a diferente de b,
  porque se calcula `-(0*a + (-b))`. Com a infinito/NaN, essas lanes podem produzir NaN em vez de b. Portanto,
  “exato em duas operações” só vale no domínio restrito declarado, não em todos os floats. No fechamento,
  declarar o caminho como mitigação para esses casos, com o rastro de AGENTS 4.1 e o destino já proposto;
  incluir casos de borda que documentem as diferenças. Não há prova nos 27 programas de que a seja sempre finito.
  A operação por lane continua a alternativa se essa limitação aparecer no jogo; não se pede criá-la nesta rodada.

**B2a (verificado por leitura):** nas formas exatas da lista, `0x202`/`0x802` são moves sem saída de predicado;
`0x224`/`0x424` com os campos fixos indicados entram nos ramos de produto zero, sem carry nem escrita de
predicado. Conferidos `ampere_isa_table.h` e os cases reais do lowering; não se inferiu isso só pelo nome MOV.
A sequência pode mudar registradores de dados, mas não o guard nem a segunda condição do BREAK/BRA. Os moves
continuam emitidos normalmente; a validação só autoriza cancelar o token. Trocar o salto único pelo laço conserva
as condições posteriores sobre destino, join, cleanup e split. O limite 64 é conservador e a recusa de 65 tem teste.

- **[D] S15-D2 — bounds e pré-varredura continuam pontos da revisão do diff.** Testar o índice contra `code.size()`
  antes de cada leitura do novo laço, inclusive sequência terminando no fim do programa. Fora de
  `prove_linear_exit`, a pré-varredura que preenche `cancellation_parent_scopes` e o atalho inicial de `case 0x942`
  ainda chamam `branches_to/branches_through_exclusive_path_to` logo após o BREAK; eles não passam a reconhecer
  automaticamente a sequência. Não achei ali uma pressuposição que autorize uma tradução errada pela extensão:
  são caminhos conservadores separados, e a prova geral permanece necessária. Preservá-los e conferir a emissão
  dos programas já aceitos; o dump deve demonstrar os quatro casos novos, sem alargar B2b.

**Rodou:** só leitura dos desenhos, consumidores, cases, tabelas, folds e executor; consulta direta ao NAK no SHA
acima; conferência analítica dos pares e das três alterações de T1; `git diff --check` dos documentos.
**Não rodou:** build, harness, IR, mutações, dump ou jogo: desenhos sem implementação deste lote. Nenhuma execução
relatada foi repetida. **Fora do desenho:** divergência preexistente do executor, exposta pelo T1 novo (S15-B1);
a tabela Maxwell deduzida em S15.4 não é corrigida nem reaberta neste parecer.

### S15.7 B1, `FSWZADD` `0xeb`: desenho fechado (planejador, 2026-11-12; sobre `1896c89`)

Substitui S15.4 como o que o codador lê (S15.4 e S15.2 ficam como registro da semântica e das fontes; NAK em
`chaotic-cx/mesa-mirror`, SHA `79f24495b6723d299c9c3dc0713c8a243d304b3b`, do parecer S15.6).

- **Problema (verificado):** `lower_to_maxwell.h`, `case 0x822`, e `ops_float.cpp`, `Visitor::FSWZADD`, só aceitam os
  bytes `0x66` e `0x5a`; 27 programas do dump usam `0xeb`, que pelo NAK é: lanes 0 e 3 recebem `b`, lanes 1 e 2
  recebem `b - a` (`a` = registrador dos bits 24 a 31, `b` = dos bits 64 a 71).
- **Mecanismo, quatro commits nesta ordem:**
  1. **Oráculo (S15-B1).** `native_shader.cpp`, `ExecuteNativeWarp`, caso `FSwizzleAdd`: os multiplicadores passam a
     ser os da tabela real de `spirv_emit_context.cpp` (`fswzadd_lut_a = {-1, 1, -1, 0}`, `fswzadd_lut_b = {-1, -1, 1,
     -1}`); hoje o código 3 usa `mb = 0`. Com um caso **independente da tradução nativa** (bloco de IR montado à mão
     com `FSwizzleAdd` e byte imediato) que confere os quatro códigos em lanes diferentes, com `a` e `b` distintos e não
     nulos, e discrimina `-b` de zero no código 3. Só teste; nenhum código de produção.
  2. **Lowering.** `case 0x822`: `0xeb` aceito; emite o `0x50f8` com o byte `0xd7` e, em seguida, a negação do destino
     sobre ele mesmo, as duas com o predicado da instrução original. A forma da negação é a que o arquivo já usa
     (lacuna local, dita na entrega). `LoweredProgram` ganha `u32 relaxed_swizzled_moves{}`, que conta os `0xeb`
     aceitos. Qualquer byte fora de `0x66`, `0x5a` e `0xeb` continua recusado com a mensagem de hoje.
  3. **Frontend direto.** `Visitor::FSWZADD`: `0xeb` aceito; `F(dest, FPNeg(FSwizzleAdd(a, b, 0xd7)))`; uma linha
     `LOG_INFO` por instrução aceita (é tempo de tradução, uma vez por programa), com o texto do item 4.
  4. **Rastro (4.1).** `shader_environment.cpp`, depois do `LowerToMaxwell` bem-sucedido: se `relaxed_swizzled_moves`
     for maior que zero, `LOG_INFO(Shader, "ampere frontend: key={:016x} lowers {} swizzled adds with move lanes (0xeb)
     as a negated table entry; signed zero and a non-finite first operand differ from hardware")`.
  Os comentários dos dois lugares passam a dizer a regra de S15.4 item 3 (códigos iguais, ordem das lanes invertida) e
  a citar esta seção.
- **Mitigação declarada (4.1; S15-D1).** *Evidência:* os 27 programas recusados do dump (S14) e a tabela herdada, que
  não tem `+b`. *O que fica relaxado:* o valor do `0xeb` só é o do hardware para operandos finitos e a menos do sinal
  do zero: com `a == b` nas lanes 1 e 2, ou `b == +0` nas lanes 0 e 3, sai `-0` onde o hardware dá `+0`; com `a`
  infinito ou NaN nas lanes 0 e 3 sai NaN onde o hardware dá `b`. *Padrão e por quê:* esta forma, porque faz os
  programas traduzirem sem opcode novo; o mecanismo exato (operação nativa própria com seleção por lane no backend,
  S15.2 item 3) não existe e só entra na fila se o defeito aparecer em jogo. *Como voltar:* não há forma exata
  selecionável hoje; recusar de novo é reverter o commit 2. *Log:* a linha do item 4 (e a do 3). *O que derrubaria:*
  artefato de NaN ou de sinal num passe que use esses programas; `nvdisasm` ou hardware mostrando `-b` no código 3.
- **Dono, thread e lifetime:** não muda (tradução; o campo novo é do resultado do lowering, lido por quem o chamou).
- **Não muda:** `0x66` e `0x5a` (mesmas instruções, bit a bit); o `FSWZADD` do Maxwell, a tabela e `EmitFSwizzleAdd`;
  os folds de `constant_propagation_pass.cpp`; `NATIVE_TRANSLATOR_SALT` (só programas recusados mudam).
- **Testes:**
  - o caso do commit 1; mutação: restaurar `mb = 0` no código 3 derruba por asserção.
  - **T1, valor por lane** (irmão de "Native quad butterfly and swizzled add retain horizontal and vertical
    differences"): `a` e `b` finitos, distintos entre si e por lane, não nulos, byte `0xeb`, 32 lanes: `id & 3` em
    `{0, 3}` dá exatamente `b`; em `{1, 2}`, `b - a`. O esperado vem da semântica, **não se ajusta ao executor**.
    Mutações que têm de derrubar: `0xd7` sem a negação; `0x14`; a negação com o byte errado (`0xeb` cru).
  - **T1b, bordas documentadas** (S15-D1): `a == b` nas lanes 1 e 2 (`-0`), `b == +0` nas lanes 0 e 3 (`-0`), `a`
    infinito nas lanes 0 e 3 (NaN), cada asserção com um comentário dizendo o valor do hardware e que a diferença é
    a mitigação desta seção.
  - **T2, lowering puro** (`[red-type]`): `0xeb` emite as duas instruções com o predicado nas duas (caso com guard) e
    com destino igual à fonte `a`; `relaxed_swizzled_moves` conta; `0x66` e `0x5a` emitem o de hoje e contam zero;
    `0x00` continua recusado com a mesma mensagem.
  - **T3, dump:** `drv.cpp` sobre `dump_jogos_11-11.zip`: os 27 deixam de parar em "native swizzled add mode"; a
    entrega diz em que cada um para depois, se parar (contagem por motivo).
- **Medidas e validação:** `native-shader-harness` (`run.sh`, `mutants.sh`, `ir_suite.sh` nos casos da área) e
  `msvc-check`. Windows: Ocarina, cena 3D: a linha do item 4 aparece, o grupo some das recusas, imagem comparada com a
  de hoje. Sem A/B (uma multiplicação a mais em programas que hoje não rodam).
- **Deixas do revisor:** S15-B1: aceito (verificado: `ExecuteNativeWarp` dá `mb = 0` no código 3; a tabela dá `-1`),
  é o commit 1. S15-D1: incorporada (mitigação declarada, T1b, linha de log).
- **Pare se:** a negação no lowering pedir registrador de rascunho; algum fold ou passe casar o `0xd7`; o caso do
  commit 1 mostrar outra divergência entre o executor e a tabela além do código 3.

### S15.8 B2a, `BREAK` seguido de moves: desenho fechado (planejador, 2026-11-12; sobre `1896c89`)

- **O desenho é S15.5 como está** (aprovado em S15.6, sem bloqueante): problema, tabela das quatro formas, limite de 64,
  o que não muda, T1 a T3 e mutações. O codador lê S15.5 e este acréscimo.
- **Deixas do revisor:** S15-D2: incorporada (verificado na leitura de `prove_linear_exit`: o `if` de hoje lê
  `code[branch_index]` antes de testar o tamanho). Acréscimos ao desenho:
  1. o laço testa `branch_index < code.size()` **antes de cada leitura**; caso de teste com a sequência terminando no
     fim do programa (recusa, sem leitura fora);
  2. a pré-varredura que preenche `cancellation_parent_scopes` e o atalho do começo do `case 0x942`
     (`branches_to`, `branches_through_exclusive_path_to`) **não mudam**: continuam conservadores;
  3. a entrega mostra que os programas já aceitos emitem o mesmo: os casos `[native-shader]` de cancelamento com o
     mesmo resultado antes e depois, e a contagem por motivo do `drv.cpp` igual fora dos 4 programas.
- **Pare se:** os 4 programas da forma 2 não passarem só com o laço (pediria mexer na pré-varredura: volta ao
  planejador); algum programa hoje aceito mudar de saída.

### S15.9 Relato: B1, `FSWZADD` `0xeb` como a negação do `0xd7` (codador, 2026-11-12; `814f427..4ecbce1`)

Quatro commits, na ordem de S15.7.

1. **`e660f99`, oráculo (S15-B1).** `ExecuteNativeWarp`, caso `FSwizzleAdd`, indexa as duas tabelas do backend
   (`lut_a = {-1, 1, -1, 0}`, `lut_b = {-1, -1, 1, -1}`); antes o código 3 dava `mb = 0`. Caso novo, sobre IR montado à mão:
   `Warp executor swizzled add follows the backend table for every code` (bytes `0xe4`, `0x00`, `0x55`, `0xaa`, `0xff`; `a`
   e `b` distintos e não nulos por lane). Mutação pedida (restaurar `mb = 0` no código 3): derruba 2 seções por asserção. Os
   códigos 0, 1 e 2 já batiam com a tabela: nenhuma outra divergência (verificado no código e no caso).
2. **`50d8660`, lowering.** `case 0x822`: `0xeb` emite o `0x50f8` com o byte `0xd7` e, no mesmo predicado, o
   `LOP32I.XOR 0x80000000` do destino sobre ele mesmo, a negação que `materialize` já usa no arquivo (sem registrador de
   rascunho). `LoweredProgram::relaxed_swizzled_moves` conta os `0xeb`. `0x66` e `0x5a` emitem o de hoje; outro byte recusa
   com a mesma mensagem.
3. **`08fa37b`, frontend direto.** `ops_float.cpp`, `Visitor::FSWZADD`: `0xeb` vira `FPNeg(FSwizzleAdd(a, b, 0xd7))`, com uma
   linha `LOG_INFO` por instrução aceita. O comentário diz a regra de S15.4 item 3.
4. **`4ecbce1`, rastro.** `shader_environment.cpp`, depois do `LowerToMaxwell` bem-sucedido: `ampere frontend: key=… lowers N
   swizzled adds with move lanes (0xeb) as a negated table entry; signed zero and a non-finite first operand differ from
   hardware`.

**Testes (`native_shader.cpp`):** T1 `Native swizzled add with move lanes gives b and b minus a by lane` (32 lanes, destino R12
e destino igual à fonte `a`; o esperado vem da semântica do NAK); T1b `… differs from hardware only at the documented edges`
(`-0` com `a == b` nas lanes 1 e 2 e com `b == +0` nas lanes 0 e 3; NaN com `a` infinito nas lanes 0 e 3; cada asserção com o
valor do hardware no comentário); T2 `… lowers to a negated table entry under the same guard` (`[red-type]`: as duas
instruções com o predicado da original em `@PT` e `@P0`, destino igual a `a`, o contador, `0x66`/`0x5a` sem negação e
contador 0, `0x00`/`0x14`/`0xd7` recusados). **O guarda só é conferido palavra a palavra (T2):** o executor de warp roda um
bloco só e não modela instrução predicada (lacuna local; os casos de T1 com `@P0` saíram por isso).

**Pare se, conferido (verificado):** a negação não pede rascunho; nenhum fold casa o `0xd7`: `FoldFSwizzleAdd` só age em
`0x99` e `0xA5`, e `FindGradient3DDerivatives` exige que a coordenada seja o próprio `FSwizzleAdd`, mas o valor do `0xeb`
chega ao consumidor já passado pelo XOR (lowering) ou pelo `FPNeg` (frontend direto); o caso do commit 1 não mostrou outra
divergência.

**Verificação:**
- Mutações, `s15_mutants.py`, família `b1-swizzled-add-moves`: 7 de 7, controle 0 de 3, por asserção (sem negação; byte
  `0x14`; byte `0xeb` cru negado; inversão sem o predicado; sem contar; `0xeb` recusado; qualquer byte aceito). Mais a
  mutação do oráculo, à mão (acima).
- `[native-shader]` caso a caso contra a base `814f427`: 401 casos com o mesmo código de saída, mais os 4 novos passando.
- `run.sh`: 4 casos / 104 asserções, sem aviso no TU gerado. `msvc-check 814f427`: 4 arquivos, 4 verificados, 0 achados.
- `drv.cpp` sobre o zip: dos 27 programas, **23 traduzem inteiros** e **4 passam a parar em `native barrier cancellation
  mode`**, `BREAK` `0x942` com token 2 (`00020942 00000000 03800000`; programas `…151902400`, `…152102400`, `…155f81400`,
  `…156781400`). Total no zip: 36 aceitos, 13 `exit path`, 6 `ISBERD`, 4 `cancellation mode`.

**Lacunas locais decididas:** a forma da negação (`LOP32I.XOR`, a de `materialize`); o guarda conferido só no T2; o frontend
direto (`EDEN_NATIVE_FRONTEND=ampere`, fora do padrão) sem caso próprio: não há gancho para traduzi-lo nos testes, ele só
compila no `ir_suite`.

**Não rodou:** a comparação com Eglantine e Lichii (o classificador da sessão recusa compilar o código dos forks); jogo.

```text
Item: S15 B1. Commits: `814f427..4ecbce1` (4 commits). Relato: `native-shader-gaps.md` S15.9.
Harnesses: [native-shader] caso a caso igual à base mais 4 novos; run.sh 4 casos / 104 asserções.
Mutações: b1 7/7 (controle 0/3); oráculo 1/1 à mão; por asserção.
msvc-check: 4 file(s): 4 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: nenhum (shader_environment.cpp passou pelo msvc-check).
Só o Windows confirma: a linha "lowers N swizzled adds" no Ocarina, o grupo fora das recusas, a imagem contra a de hoje.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (tradução; uma instrução a mais por FSWZADD 0xeb).
Lacunas locais decididas: negação por LOP32I.XOR; guarda só no T2; frontend direto sem caso.
Parei por: fim da entrega.
```

### S15.10 Relato: B2a, `BREAK` seguido de uma sequência de moves (codador, 2026-11-12; `5cb1b61..16ba3cd`)

Um commit, `16ba3cd` (`lower_to_maxwell.h`, `prove_linear_exit`). O `if` que pulava uma instrução virou um laço que pula
até 64 moves das quatro formas de S15.5 (`0x202` e `0x802` com `words[2] == 0xf00`; `0x224` e `0x424` nas formas de move
de hoje) com o guard igual ao do `BREAK`. Move com outro guard, ou instrução fora da lista, termina a sequência; o que vem
depois tem de ser o `BRA` (ou o par do `split_exit`), como antes. O tamanho é testado antes de cada leitura (S15-D2). A
pré-varredura de `cancellation_parent_scopes`, o atalho do começo do `case 0x942` e `prove_exit_path` não mudaram.

**Forma real (verificado no zip, `…11615dcc00` em `0x8a80`):** `@P0 BREAK B1`, 13 `@P0 MOV` de registrador e um `@P0 MOV`
imediato (`00530802 c61c4000 00000f00`), depois `@P0 BRA`.

**Testes (`native_shader.cpp`):** um construtor (`BreakRunProgram`: BSSY B0 e B1, `BREAK`, os moves, `BRA` ao join externo,
caminho normal com um `MOV` marcador) e dois casos.
- T1 `Native cancellation accepts a run of guarded moves before the exit branch`: as quatro formas, uma de cada, com `@P0` e
  com o irmão sem guard; os moves emitidos mantêm o guard; no CFG traduzido, as lanes do `BREAK` saem pelo desvio e pulam o
  trabalho do caminho normal, as outras o fazem. **Lacuna local:** o T1 confere caminho (CFG), não valor dos registradores:
  os moves são traduzidos pelos próprios `case`, que não mudaram, e o executor de valores não roda um programa com desvio.
- T2 `Native cancellation refuses a run with another guard, another instruction or too many moves`: `!P0`, `P1`, sem guard,
  `0x820`, comparação inteira (escreve predicado), `0x947` no meio, `0x202` de outra forma, 65 moves (64 aceitos), e a
  sequência que chega ao fim do programa. Todas com a mensagem de hoje.
- A sequência que termina no fim do programa rodou também sob ASan num driver avulso: recusa limpa; com a checagem de
  tamanho tirada, `heap-buffer-overflow`.

**Verificação:**
- Mutações, `s15_mutants.py`, família `b2a-break-move-run`: 6 de 6, controle 0 de 2, por asserção (guard ignorado; qualquer
  opcode; sem limite; volta a um move só; `0x802` fora da lista; `0x202` de qualquer forma).
- `[native-shader]` caso a caso contra `5cb1b61`: 405 casos com o mesmo código de saída, inclusive os de cancelamento, mais os
  2 novos. `run.sh` sem aviso no TU gerado. `msvc-check 5cb1b61`: 2 arquivos, 2 verificados, 0 achados.
- **Programas já aceitos emitem o mesmo (S15.8 item 3):** um driver avulso traduziu cada programa do zip com o header de antes
  (`5cb1b61`) e o de agora: os 497 aceitos antes emitem as mesmas palavras (hash por programa).
- `drv.cpp` sobre o zip: os 4 da forma 2 passam do lowering **inteiros**; os 9 da forma 1 continuam em `exit path`; os outros
  grupos não mudam. Total: 40 aceitos, 9 `exit path`, 6 `ISBERD`, 4 `cancellation mode` (o `BREAK` de token 2 de S15.9).
  **Até onde chegam:** o fim do lowering. A tradução para IR deles não rodou na nuvem: são `.bin` recusados, sem estágio no
  nome, e a sonda de texturas só traduz `.ash` de vértice e fragmento.

**Pare se, conferido:** os 4 passaram só com o laço; nenhum programa aceito mudou de saída.

**Não rodou:** comparação com os forks; jogo.

```text
Item: S15 B2a. Commits: `5cb1b61..16ba3cd` (1 commit). Relato: `native-shader-gaps.md` S15.10.
Harnesses: [native-shader] caso a caso igual à base mais 2 novos; run.sh sem aviso; ASan no caso truncado.
Mutações: b2a 6/6 (controle 0/2), por asserção.
msvc-check: 2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: nenhum.
Só o Windows confirma: a contagem de recusas por motivo no Ocarina e a imagem.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (tradução).
Lacunas locais decididas: construtor BreakRunProgram; T1 por caminho do CFG, não por valor.
Parei por: fim da entrega.
```

### S15.11 B2b, forma 1 do `BREAK` (9 programas): levantamento das variantes e decisão de ordem (planejador, 2026-11-12; pré-desenho; sobre `ad22221`)

Levantamento por subagente (cópias instrumentadas fora do repositório, `drv.cpp` sobre o dump; nada commitado). Grau:
**relato de execução do subagente**; o planejador conferiu por leitura a regra dos forks (Eglantine `origin/nx2`
`6be10b5c1`, `lower_to_maxwell.h`, `case 0x945: case 0x941: case 0x942`), o laço de cancelamento e o `case 0xb82`
nossos; não repetiu as execuções. Linhas de `lower_to_maxwell.h` em `c392820`.

**1. Forks.** Nenhum fork aceita os 9 programas; todos aceitam os 4 da forma 2.

| Fork e ponta | Forma 2 (4) | Forma 1 (9) |
| --- | --- | --- |
| Eglantine `origin/nx2` `6be10b5c1` (o clone do Djihads80 é igual) | aceita | recusa no fim do programa: "native program has no unconditional EXIT" |
| Fritchii tag `fritchii-v5.8.4` `4f5c53149` e `origin/nx2` `f66ea633d` | aceita | mesma recusa |
| zortos293/lichii `origin/nx2` `2eb5f081c` | aceita | mesma recusa |

- **A regra deles para a barreira:** `BSSY`, `BSYNC` e `BREAK` são **no-ops**, sem prova ("Eden runs threads
  independently, so all three are no-ops"). Por isso passam de todos os `BREAK`. O nosso lowering emite tokens de
  verdade (SSY/PBK/SYNC/BRK) e prova a saída; a regra deles não encaixa sem trocar esse modelo, e já foi recusada como
  forma local na revisão do S10 (seção "Critério 2 e o que ficou de fora").
- **Onde eles param:** os programas têm `BRX` (`0x949`), que os forks não fecham (*relato; o `drv.cpp` roda sem o mapa
  de endereços capturado, então não se sabe se em jogo o fork os aceitaria*). O nosso lowering trata o `BRX` à parte.
- **Consequência para a ordem (hipótese forte, não medida em jogo):** o Fritchii mostra o Ocarina com sombras e
  materiais (capturas de 2026-11-11) **recusando estes mesmos 9 programas**. Eles não são o que falta para a nossa
  imagem chegar à dele.

**2. As variantes.** Cada um dos 9 programas tem 26 `BREAK`: 11 passam hoje, 15 são recusados, com as mesmas formas
nos 9 (135 registros, 9 formas). `g` é o guard do `BREAK`; "escopos" é `barrier_tokens.size()`.

| Forma | Escopos | Depois do `BREAK` | Por programa | Onde cai hoje |
| --- | --- | --- | --- | --- |
| A | 2 | `@!g BRA` para o join interno; comparação; adiante um `@P EXIT` condicional | 1 | `prove_linear_exit`: guard do `BRA`; `prove_exit_path`: qualquer `EXIT` devolve falso |
| B | 2 | `@g BRA` para um trecho reto, antes do join externo, em que outros desvios também entram | 1 | `exclusive_cleanup`; `prove_exit_path`: `EXIT` |
| C | 2 | `@g FMUL` imediato (`0x820`); `@g BRA` para o join externo | 1 | as duas provas querem o `BRA` logo depois (ou um move) |
| D | 3 | `BREAK` do escopo mais interno; `@!g BRA` para o `BSYNC` desse escopo; `BRA` | 6 | laço de cancelamento ("native barrier cancellation mode"): exige um `BREAK` consecutivo por escopo interno; **as provas nem são alcançadas** |
| E | 3 | `@g BRA` para dentro do corpo do escopo do meio | 2 | idem |
| F | 3 | `@g BRA` para dentro do corpo do escopo mais interno | 1 | idem |
| G | 4 | `@!g BRA` para dentro do corpo do escopo mais interno | 1 | idem |
| H | 4 | `@g BRA` para dentro do corpo do escopo 2 | 1 | idem |
| I | 4 | `@g 0x81c` (**escreve predicado**); `@g BRA` para o `BSYNC` do escopo 3 | 1 | idem |

- **A, B e C (3 por programa, 27):** dois alargamentos das provas as aceitam no protótipo: (1) `EXIT` condicional
  simples na busca de `prove_exit_path` como "o ramo tomado termina, o não tomado segue"; (2) sequência de instruções
  de dados com o guard do `BREAK` que não escrevem predicado (não só os moves de S15.5).
- **D a I (12 por programa, 108):** um `BREAK` só, do escopo mais interno, com outro escopo interno ainda aberto entre
  ele e o SSY externo. Pedem **cancelamento por escopo** (cancelar só o do topo e provar que a saída termina no join
  do pai) e mexer também na **pré-varredura** que decide quais escopos pais viram escopos de sync
  (`cancellation_parent_scopes`, começo do arquivo; aplicada no `case 0x945`). Forçar a aceitação no `case 0x942` não
  dá uma pilha certa no Maxwell para estas formas (*inferido da leitura, não executado*). A forma I ainda traz uma
  escrita de predicado entre o `BREAK` e o `BRA`, que as provas de hoje tratam como proibida.

**3. Depois dos `BREAK`.** Com todos forçados, os 9 param em **mais um** obstáculo, um por programa: `LDC` indexado
(`0xb82`) com o campo de largura (bits 73 a 75) igual a 2; o `case 0xb82` só aceita 0, 4 e 5 ("native indexed constant
load mode"). Com esse também contornado, os 9 passam do lowering. Os forks passam dele (chegam ao fim do programa).

**4. Decisão (planejador): o B2b fica `aberto`, atrás de B3 e de P-2, e não se desenha agora.**
- *Motivo:* A a C sozinhas não fazem nenhum programa traduzir; o que falta (D a I) é mudança de contrato do modelo de
  reconvergência, com pré-varredura, mais o `LDC` de largura 2; e a referência que mostra a imagem certa recusa os
  mesmos programas (item 1). Custo alto, ganho de imagem não demonstrado.
- *O que o traria de volta:* a rodada do S13d (ou a seguinte) mostrar, com as sombras ligadas, defeito de imagem ou
  recusa por segundo que caia nestes 9 programas (as chaves aparecem no log de recusas); ou um fork passar a
  aceitá-los. A hipótese de S15 item 3 (computes que preenchem as listas de luz) **continua sem confirmação**: a
  contagem de recusas por chave na próxima rodada do Ocarina decide.
- *Se voltar, a ordem de trabalho:* (i) decidir entre manter o modelo de tokens com cancelamento por escopo ou
  adotar a regra dos forks (no-op) para programas com `BREAK` aninhado: é mudança de padrão de um caminho que outros
  jogos usam, com desenho e A/B de imagem no Bananza, que tem `BREAK` aceito hoje; (ii) `LDC` de largura 2 como porte
  (os forks o aceitam); (iii) só então A a C.
- **B2a não muda:** os 4 programas da forma 2 não têm outro obstáculo (passam inteiros no protótipo e nos forks).

**Não verificado:** tradução em IR ou SPIR-V de qualquer um dos 13; correção da aceitação forçada; se os forks
aceitariam os 9 em jogo; a classificação dos destinos dos desvios (conferida à mão pelo subagente em 2 dos 9).

### S15.12 Parecer do diff do lote A sobre `d89f3c5` (revisor, 2026-11-12)

**Veredito: aprovado. [B] abertos: nenhum.** Peças: `ccb27b3`, `1f3d433`, contra S15 item 1, S10.2 e relato S15.1.
**Verificado por leitura:** o offset de ATOMS é byte offset de 24 bits, alinhado, convertido nos 22 bits do campo
Maxwell por `offset >> 2`; o leitor Maxwell multiplica por quatro e interpreta o campo relativo com sinal quando
há registrador de endereço. O byte baixo continua restrito; offset com stride e desalinhado recusam. A forma antiga
sem offset mantém a escala do endereço. AST entra na tabela de pressão com dado em 32, número de componentes em
74, Ra em 24 e vértice em 64, conforme o case real; o teste força reserva R200 e distingue banco de sombra de
registradores baixos. A guarda comum S9-B1 permanece, incluindo recusa do quarteto cruzado. Nenhum mecanismo de
reconvergência ou reserva foi trocado. Os dois helpers/testes são escolhas locais compatíveis.
**[D] novos:** nenhum. Comparação com forks não executada, conforme limitação explícita do relato; a aceitação aqui
é sustentada pela codificação e pelos testes de valor, não por suposta equivalência com execução nos forks.
**Rodou:** só leitura do diff, consumidores, testes, runner e registro; `git diff --check`. **Conferido sem repetir:**
399 casos com a mesma saída da base, 2 novos; run 3 casos / 61 asserções; mutações A1 5/5 e A2 4/4, controles 0/2;
msvc-check 3/3, 0 achados; sonda relatada com 11 programas novos aceitos inteiros. **Não rodou:** execuções já
relatadas, novo build, forks ou jogo. **Fora do diff:** nada. Imagem/recusas no Windows continuam devidas.

### S15.13 Parecer do diff de B1 sobre `d89f3c5` (revisor, 2026-11-12)

**Veredito: aprovado. S15-B1 fechado; [B] abertos: nenhum.** Peças: `e660f99`, `50d8660`, `08fa37b`, `4ecbce1`,
contra S15.7 e relato S15.9.
**Verificado por leitura:** o oráculo agora reproduz as duas tabelas do backend, e o teste independente de IR cobre
os quatro códigos, inclusive `-b` no 3. O lowering aceita só os três bytes fechados; `0xeb` emite `0xd7` seguido de
XOR do sinal no próprio destino, ambos com o predicado da original. Não há rascunho nem perda por alias com a fonte.
T2 confere as palavras e mata a negação sem guard; T1/T1b conferem valores e as bordas declaradas. O frontend direto
usa `FPNeg(FSwizzleAdd(...))`, como fechado. Contador e linhas de tradução anunciam a mitigação e seus limites;
S15-D1 e o rastro de 4.1 incorporados, sem prometer exatidão geral dos floats. Os bytes antigos e os folds permanecem.
- **[D] S15-D3 — cobertura do frontend direto e de execução predicada é parcial.** O caminho experimental direto
  não tem caso próprio; o executor de warp não executa predicação, então a prova do guard de T2 é estrutural.
  Isso não invalida a codificação conferida, mas os testes não provam a execução completa desse frontend. Manter
  essa limitação ao interpretar a entrega; acrescentar cobertura se esse caminho virar padrão ou houver defeito nele.
**Rodou:** só leitura de diff, oráculo, testes/mutações, consumidor e log; `git diff --check`. **Conferido sem repetir:**
401 casos com a mesma saída da base mais 4 novos; run 4/104; mutações B1 7/7, controle 0/3, e mutação manual do
oráculo por asserção; msvc-check 4/4, 0 achados. Sonda: 23/27 aceitos inteiros; os quatro BREAK seguintes são alcance
não resolvido, não regressão demonstrada deste lote. **Não rodou:** testes relatados, novo build, forks ou jogo.
**Fora do diff:** nada; S15.11 não foi revisado. Imagem e rastro num log real continuam devidos no Windows.

### S15.14 Parecer do diff de B2a sobre `d89f3c5` (revisor, 2026-11-12)

**Veredito: aprovado. [B] abertos: nenhum.** Peça: `16ba3cd`, contra S15.5/S15.8 e relato S15.10.
**Verificado por leitura:** teste de tamanho antes de cada leitura; 64 moves aceitos, 65 recusados; só as quatro
formas e o guard do BREAK passam. Os ramos depois da sequência continuam com as provas de antes, inclusive segunda
condição, destino, cleanup e split. Pré-varredura e atalho inicial não mudaram. S15-D2 incorporada. A mudança só
alarga a prova; os moves passam pelos próprios cases sem reescrita nova. T1 verifica o CFG e os predicados emitidos;
T2 distingue as recusas necessárias e a entrada truncada.
- **[D] S15-D4 — a prova de execução nova cobre caminho, não valores.** A lacuna é declarada e aceitável para esta
  mudança da prova, com tradutores dos moves preservados; não apresentar T1 como execução dos valores dos quatro
  programas reais. O relato de 497 programas com palavras iguais sustenta a preservação da emissão antiga, não
  prova imagem dos quatro novos; essa confirmação continua na rodada do Ocarina.
**Rodou:** só leitura do diff, cases, testes, runner e registro; `git diff --check`. **Conferido sem repetir:** 405 casos
com a mesma saída da base mais 2 novos; mutações 6/6, controle 0/2; ASan no truncado, com/sem bounds; 497 programas
com mesmas palavras, quatro novos passando inteiros no lowering; msvc-check 2/2, 0 achados. **Não rodou:** execuções
relatadas, novo build, IR dos quatro programas, forks ou jogo. **Fora do diff:** nada; não abrange S15.11.


### S15.15 B2b volta à fila: pedido de investigação com protótipo ao codador (planejador, 2026-11-12; sobre `23e3908`)

**Por que volta.** S13.49: os computes `0x114996d600` e `0x114992d600` (forma 1 de S15.11) são recusados em toda
partida do Ocarina, milhares de dispatches. Os forks tratam a barreira como no-op e, em jogo, com as tabelas de `BRX`
capturadas, é provável que os rodem (*hipótese*: na ferramenta eles só paravam no `BRX` sem o mapa). O Ocarina deles
tem sombras e materiais; o nosso não. Não se sabe o que esses computes escrevem (*hipótese*: listas de luz).

**O que se pede: rascunho de desenho por quem tem o código na mão** (`AGENTS.md` 2, desenho de contrato, passo 1: o
codador é o autor quando a investigação pede protótipo). Não é implementação; nada vai ao `dev` além do doc.

**A ideia a investigar primeiro (do planejador; grau: hipótese de solução):** um **segundo modo do lowering só para o
programa que o modelo de tokens recusa**. Quando `LowerToMaxwell` falhar numa das recusas de barreira ("native barrier
cancellation exit path", "native barrier cancellation mode"), tentar de novo o programa inteiro com `BSSY`, `BSYNC` e
`BREAK` como no-ops, que é a regra de Eglantine `origin/nx2` `6be10b5c1`, Fritchii `fritchii-v5.8.4` e lichii
(`lower_to_maxwell.h`, `case 0x945: case 0x941: case 0x942`), deixando o fluxo só para os `BRA`. Programa aceito hoje
**não muda** (o segundo modo só roda depois da recusa); o que hoje não roda passa a rodar como nos forks, com linha de
log por programa e contador no resultado do lowering (mitigação declarada, 4.1).

**Perguntas que o rascunho tem de responder, com protótipo fora do `dev` (branch `tempo` ou cópia):**
1. No segundo modo, o que mais no nosso lowering depende dos tokens (`barrier_tokens`, `barrier_targets`,
   `barrier_sync_scopes`: `EXIT`, `BRX`, o atalho de `BRA.DIV`, os escopos não fechados) e como cada ponto se comporta
   sem eles. Quais programas do zip passam inteiros (os 9 da forma 1 e os 4 de "cancellation mode" de S15.9).
2. O `LDC` indexado de largura 2 (S15.11 item 3): o que os forks emitem para ele; porte.
3. **A semântica é a mesma para threads independentes?** O argumento dos forks é que a reconvergência só importa para
   operações de warp. Listar quais programas do segundo modo têm `SHFL`, `VOTE`, derivadas ou `FSWZADD` **depois** de
   uma barreira, onde a ordem de reconvergência poderia mudar o valor, e o que o protótipo faz neles.
4. O fluxo resultante é aceito pelo tradutor Maxwell até o IR (CFG redutível, sem pilha de SSY/PBK pendente)? Rodar a
   tradução dos 13 programas até onde a nuvem alcança e dizer onde para.
5. Que teste distingue o segundo modo do primeiro e prova que um programa aceito no primeiro nunca entra no segundo.
6. Se a ideia não fechar, dizer por quê e qual é a alternativa (cancelamento por escopo, S15.11 formas D a I).

**Resposta:** seção nova S15.16, como rascunho de desenho (problema verificado, mecanismo, o que não muda, testes,
perguntas em aberto), para uma rodada do revisor. **Pare** e reporte se o protótipo mostrar que o segundo modo muda a
saída de algum programa já aceito.

### S15.16 B2b, segundo modo do lowering (barreira como no-op): rascunho de desenho com protótipo (codador, 2026-11-12; sobre `1cb859b`; protótipo `e135888` no branch `tempo-s15b2b`)

Rascunho para uma rodada do revisor (`AGENTS.md` 2, desenho de contrato, passo 1, autor codador). Nada no `dev` além deste
texto. Protótipo e drivers: `tempo-s15b2b`, `lower_to_maxwell.h` e `tools/native-lowering-diff/s15b2b-proto/` (o `run.sh`
reproduz as contagens abaixo sobre o zip descompactado). Linhas de código citadas em `1cb859b`.

**Resumo.** A ideia fecha. O modelo de tokens não muda o fluxo por thread: protege a **pilha de SSY/PBK do CFG do Maxwell**.
Nos 488 programas do zip que os dois modos aceitam, o segundo modo dá o mesmo grafo por thread e as mesmas palavras fora das
barreiras (medido). Com três acréscimos (regra do `WARPSYNC`, `LDC` de largura 2, seletor do `I2F.U16`), os 13 programas
passam do lowering, e os 9 computes chegam inteiros ao IR. O risco que sobra é o de sempre na reconvergência de operações de
warp, e não é novo: o primeiro modo depende da mesma suposição (pergunta 3).

#### 1. Problema verificado

- **O que o token protege (verificado na leitura):** `control_flow.cpp`, `CFG::AnalyzeInst`: `SYNC` e `BRK` só desviam para
  o alvo do token no topo da pilha do bloco (`Stack::Pop`); `CFG::AddLabel` guarda a pilha do **primeiro** caminho que chega a
  um rótulo e ignora a dos outros. Uma pilha inconsistente num join faria um `SYNC` desviar para o lugar errado, em silêncio.
  As provas de `case 0x942` (`prove_linear_exit`, `prove_exit_path`, a pré-varredura `cancellation_parent_scopes`) existem
  para que isso não aconteça. Sem tokens emitidos, a pilha fica vazia e o problema não existe.
- **No hardware**, `BSSY`, `BSYNC` e `BREAK` não mexem em registrador nem desviam por thread: `BSYNC` espera as outras lanes e
  segue, `BREAK` tira a lane da espera. A única leitura dos registradores de barreira é o `BMOV`, que o lowering não aceita
  (cai em "unsupported native opcode"; nenhum no zip, verificado). Como no-op, o programa por thread é o mesmo; o que se perde
  é só a espera, isto é, a reconvergência (pergunta 3).
- **Primeiro modo contra o segundo forçado, nos programas que os dois aceitam (medido, `cfg_cmp`, uma execução):** para os
  488 programas do zip com barreira que os dois modos baixam, o CFG real do Maxwell, levado ao nível da instrução nativa com
  `BSSY`/`BSYNC`/`BREAK` transparentes, tem **as mesmas arestas**, e cada instrução não-barreira emite **as mesmas palavras**
  (deslocamento de desvio mascarado). Mutações do comparador: o `BSYNC` do segundo modo pulando uma instrução muda as arestas
  nos 488; o `WARPSYNC` do segundo modo emitindo `NOP` muda as palavras nos 4 que o têm; controle sem mutação: 0.
- **O IR não é idêntico (medido, `ir_drv`):** dos 391 programas com barreira que chegam ao IR nos dois modos, todos têm o
  mesmo multiconjunto de operações de dados; 336 diferem só na cola do estruturador (`ConditionRef`, `LogicalNot`,
  `LogicalOr`). Os blocos que o `SYNC` corta mudam a forma estruturada. Por isso o primeiro modo continua sendo o primeiro.

#### 2. Mecanismo (o protótipo, a confirmar no fechamento)

1. `LowerToMaxwellPass` ganha o modo de barreira (no protótipo, `bool barrier_noop`; no desenho, um `enum`). No segundo modo:
   - `case 0x945` e `case 0x941` não emitem nada, mas **conferem o pareamento nativo** numa pilha própria de tokens, com as
     mensagens de hoje: `BSSY` com token repetido, acima de 16 ou predicado recusa "native nested reconvergence token";
     `BSYNC` fora de ordem ou predicado recusa "native reconvergence token". É sanidade da decodificação, não pilha do Maxwell.
   - `case 0x942` não emite nada; o token tem de estar aberto ("native barrier cancellation scope", mensagem nova).
   - a pré-varredura de `cancellation_parent_scopes` não roda.
   - `case 0x948`, `WARPSYNC` de máscara cheia: emite o `MEMBAR` que o primeiro modo emite no join externo (o teste de
     `last_outer_sync_token` não tem como valer sem tokens). Máscara parcial: caminho de hoje.
   - Um desvio para uma instrução de barreira cai na próxima emitida (`source_instruction_offsets`); conferido pelo
     comparador acima.
2. `LowerToMaxwell` roda o primeiro modo (com o laço do piso uniforme de hoje). **Só** se ele recusar com "native barrier
   cancellation exit path" ou "native barrier cancellation mode", roda o segundo modo e devolve o resultado dele. O resultado
   leva `barrier_noop_mode` e `barrier_noops` (instruções descartadas); o desenho acrescenta a recusa do primeiro modo
   (mensagem e offset) para o log.
3. `shader_environment.cpp`, depois do lowering bem-sucedido: uma linha `LOG_INFO` por programa, no molde da do S15.7
   (`key=…`, N barreiras descartadas, a recusa do primeiro modo). Se o segundo modo também recusar, a exceção leva a recusa
   do segundo modo, marcada como tal (o dump de recusa já grava o offset dela).
4. **Junto, porque sem eles os 9 computes não passam (perguntas 1, 2 e 4):**
   - `case 0xb82`, `LDC` indexado de largura 2: aceita, repassada ao campo de tamanho do Maxwell (`U16`).
   - `case 0x306`, `I2F` de 16 bits: o seletor nativo (bits 60-61) é a metade; o do Maxwell (bits 41-42) é o byte. Hoje
     passa 1 para a metade alta e o frontend do Maxwell lança "Invalid U16 selector 1" (`integer_floating_point_conversion.cpp`,
     `I2F`). O protótipo passa `seletor * 2`, como o Eglantine (`origin/nx2` `6be10b5c1`, `case 0x306`). Defeito
     preexistente fora do segundo modo (ver "Fora do escopo").

**O que não muda.** Programa aceito hoje não entra no segundo modo, e o `LDC` e o `I2F` só tocam formas que hoje recusam ou
lançam. **Medido:** os 501 programas aceitos do zip, baixados com `geometry` falso e verdadeiro (1.002 lowerings), emitem as
mesmas palavras no `dev` `1cb859b` e no protótipo (`hash.cpp`); os 13 recusados por barreira passam; os 6 `ISBERD` recusam
com a mesma mensagem. `[native-shader]` caso a caso, mesmos objetos, header do `dev` contra o do protótipo: 399 de 408 com o
mesmo código de saída; os 9 que mudam são todos asserções `REQUIRE_FALSE(LowerToMaxwell(...))` sobre formas de barreira que o
primeiro modo recusa (lista em "Testes"). `NATIVE_TRANSLATOR_SALT` não sobe pelo mesmo motivo de S15.5.

#### 3. As seis perguntas de S15.15

**1. O que depende dos tokens e como fica sem eles (verificado na leitura, com o efeito medido no zip).**

| Ponto | Primeiro modo | Segundo modo |
| --- | --- | --- |
| `case 0x945` / `0x941` | SSY ou PBK; SYNC ou BRK | nada; pareamento nativo conferido |
| `case 0x942` e a pré-varredura | provas de saída; `cancellation_parent_scopes` | nada |
| `case 0x948`, `WARPSYNC` cheio | `MEMBAR` só no join externo logo depois do `BSYNC`; solto, `NOP` se nada o alcança | `MEMBAR` sempre (mais ordem de memória que o solto; nos 4 aceitos do zip é a forma do join) |
| `case 0x94d`, `EXIT` incondicional | recusa com escopo aberto ("native unclosed reconvergence scope") | não recusa: por thread, sair dentro do escopo é exato; o fim do programa continua decidido pelos desvios pendentes, pelos alvos de `CALL` e pelo `BRX` |
| `case 0x944`, `CALL` | a forma de laço exige pilha vazia; a forma de limpeza dentro do escopo usa `barrier_targets` | a primeira passa a valer dentro de escopo nativo; a segunda não existe e cai na ligação geral (pode recusar; nenhum caso no zip) |
| `case 0x950`, `RET` | exige pilha vazia | sempre vazia |
| `BRA.DIV` | atalho sempre tomado | igual (não depende de token) |
| `BRX` | tabela capturada | igual; a guarda de `NativeProgramAddress` (entrada num `MEMBAR` logo depois de `SYNC`) não dispara, porque não há `SYNC` |

Programas do zip (`drv.cpp` e `ir_drv`, uma execução): os 9 da forma 1 e os 4 de "cancellation mode" de S15.9 passam
**inteiros** pelo lowering. Antes de passar, o segundo modo parou no `WARPSYNC` (13 programas, resolvido pela regra acima) e
os 9 computes no `LDC` de largura 2 (o que S15.11 item 3 previa). Total no zip: 53 aceitos, 6 `ISBERD`.

**2. `LDC` indexado de largura 2 (verificado na leitura).** O Eglantine repassa ao Maxwell qualquer largura até 5
(`case 0xb82`, `width << 48`); a numeração nativa (bits 73-75) e a do Maxwell (`load_constant.h`, `Size`: U8, S8, U16, S16,
B32, B64) são a mesma. Nós aceitamos 0, 4 e 5. Porte: aceitar 2, que vira `GetCbuf` de 16 bits sem sinal
(`LDC::Size::U16`; o backend tem `EmitGetCbufU16`). 1 e 3 (com sinal) caberiam pela mesma tabela, mas não aparecem no zip;
proponho deixá-los recusados até haver amostra.

**3. A semântica é a mesma para threads independentes?** Por thread, sim (item 1 do problema). A diferença está na
reconvergência das operações de warp, e ela não é nova: como o grafo por thread dos dois modos é o mesmo, o segundo modo
depende da mesma suposição que o primeiro, a de que o SPIR-V reconverge as invocações no merge estruturado. O que muda é a
forma estruturada (cola do IR, item 1), e por isso a suposição não está provada para os 13. Inventário (script sobre o zip,
verificado; "escopo com `BREAK`" é um `BSSY` cujo intervalo contém um `BREAK`):
- **9 computes**, por programa: `VOTE`/`VOTEU` 7, `SHFL` 5, `REDUX` 1, `WARPSYNC` 6 ou 7, nenhum `FSWZADD`. São 5
  agregações de atômico por warp:
  - **2 em linha reta** (`VOTEU.ANY` → líder → `ATOMG` do líder → `POPC` da máscara → `SHFL` do líder), mais o `REDUX` logo
    depois de um `VOTEU`: usam a máscara ativa de fato, então dão o valor certo para qualquer subconjunto de lanes ativas.
    Não dependem de reconvergência (verificado na leitura das palavras).
  - **3 que atravessam um escopo** (`VOTE` antes do `BSSY`, o líder faz o atômico dentro, `BSYNC`, `SHFL` do líder depois):
    dependem de as lanes que votaram estarem juntas no `SHFL`. Se não estiverem, o `SHFL` lê o líder fora do grupo ativo e o
    deslocamento sai errado. Em nenhuma das 3 há `BREAK` entre o voto e o `SHFL` (verificado): o escopo é um `if` simples,
    a mesma forma que o primeiro modo já aceita em outros programas.
- **4 fragmentos:** os `FSWZADD` (2 ou 8) e os `SHFL` (6 ou 12) ficam todos **antes** do escopo com o `BREAK`. Dos `TEX`
  (candidatos a derivada implícita), 7 ficam dentro desse escopo e 6 depois.
- **O protótipo não faz nada especial nesses pontos.** Proposta: a rodada no Windows decide, com a imagem e as recusas
  (pergunta 5); se as sombras ou as luzes saírem erradas, o primeiro suspeito são as 3 agregações que atravessam escopo
  (*hipótese*).

**4. O fluxo resultante chega ao IR? (medido, `ir_drv`, frontend real, ambiente sintético com as tabelas de `BRX` do zip)**
- **Os 9 computes chegam inteiros ao IR** (as duas cópias de cada um, `rejected_at` e `brx_stage0`). Antes, paravam no
  `I2F.U16` da metade alta (item 4 do mecanismo).
- **Os 4 fragmentos param no `texture_pass`, no mesmo lugar que os aceitos param neste ambiente:** "table size 0 bytes"
  (o ambiente não tem o conteúdo do buffer constante da tabela; 74 aceitos param aí) e, nas capturas completas de
  `…1151902400` e `…1152102400`, "Unresolved buffer-backed texture expression Phi" (família de B3; 23 aceitos param aí).
- O CFG do Maxwell aceita os 13 sem pilha pendente (nenhum token é emitido). O SPIR-V não compila na nuvem.

**5. Teste que distingue os modos e prova que um programa aceito no primeiro nunca entra no segundo.** Em
`native_shader.cpp`:
- **T1, aceito continua no primeiro modo:** os construtores dos casos de cancelamento que o primeiro modo aceita hoje
  (Bananza e B2a): `barrier_noop_mode == false`, `SSY`/`PBK`/`SYNC`/`BRK` presentes nas palavras, as mesmas palavras de hoje.
- **T2, forma D de S15.11 (`BREAK` do escopo de dentro com outro escopo aberto):** `LowerToMaxwellPass` no primeiro modo
  recusa com "native barrier cancellation mode"; `LowerToMaxwell` aceita, `barrier_noop_mode == true`, a contagem certa,
  nenhum `SSY`/`PBK`/`SYNC`/`BRK` nas palavras. No CFG traduzido, as lanes do `BREAK` chegam ao join externo pelo desvio e
  as outras passam pelo join de dentro (o molde do T1 de S15.10).
- **T3, recusa por outro motivo não entra no segundo modo:** "native reconvergence token", "native unclosed reconvergence
  scope" e um opcode não suportado continuam com a mensagem do primeiro modo e `barrier_noop_mode == false`.
- **T4, recusa no segundo modo:** a forma D com um `BSYNC` fora de ordem, um `BREAK` de token fechado e um `BMOV` recusam,
  com `barrier_noop_mode == true`.
- **T5, `LDC` de largura 2 e `I2F.U16` da metade alta**, testes de valor (o deslocamento de 16 bits; a metade alta lida).
- **Os 9 casos que mudam** (`… exits the inner scope without revisiting it`, `… two nested barriers preserves the outer
  join`, `… leaves the inner scope through exclusive cleanup`, `… reaches the parent join through exclusive code`,
  `… retains its enclosing scopes at a parent join`, `… visits only its selected cleanup path`, `… proves a forward cleanup
  after intervening data`, `… refuses a run with another guard, another instruction or too many moves`, `… discards only the
  inner frame at a parent join`) passam a afirmar a recusa **do primeiro modo**, chamando a passagem dele. Cada um ganha a
  asserção de que `LowerToMaxwell` cai no segundo modo.
- **Mutações:** tentar de novo em qualquer recusa (derruba T3); rodar o segundo modo primeiro (derruba T1); emitir o
  `SYNC` no segundo modo (derruba T2); tirar o pareamento (derruba T4); aceitar `LDC` de qualquer largura (derruba o caso de
  recusa de 1 e 3).
- **Corpus:** `cfg_cmp` e `hash.cpp` sobre o zip, como na seção 1 (488 iguais; 1.002 lowerings iguais). Sugiro levar o
  `cfg_cmp` para `tools/native-lowering-diff/` como ferramenta de investigação; decisão do planejador.

**6. Se não fechasse.** Fecha, pelos itens 1 e 4. O cancelamento por escopo (S15.11, formas D a I) mexeria na pré-varredura e
nas duas provas para manter a pilha do Maxwell certa em formas que o segundo modo traduz por thread com o mesmo grafo. Ainda
precisaria do `LDC` e do `I2F` e deixaria o risco da pergunta 3 igual. Não recomendo.

#### 4. Perguntas em aberto (para o revisor e o fechamento)

1. **Política ou padrão.** O segundo modo aceita programas que hoje não rodam. Isso é mudar um padrão (`AGENTS.md` 4)? Ou é
   tradução exata por thread, como B1 e B2a, que entraram sem chave? Proponho uma chave L4 (`EDEN_POLICY`,
   `barrier_noop_fallback=on|off`, padrão `on`) só para o A/B de imagem no Ocarina; o planejador decide.
2. **Quais recusas abrem o segundo modo.** O protótipo usa as duas de S15.15. "native barrier cancellation bounds",
   "native unclosed reconvergence scope" e "native warp synchronization mode/bypass" também são recusas do modelo de tokens;
   nenhuma aparece no zip. Ficam fora até haver amostra?
3. **`WARPSYNC` solto no segundo modo:** `MEMBAR` sempre (protótipo) ou `NOP` quando nada o alcança, como no primeiro modo?
4. **O seletor do `I2F` vai junto ou como item à parte?** É defeito do primeiro modo, mas só esses 9 computes o alcançam
   no zip.

#### 5. Fora do escopo, achado na investigação

- **`I2F.U16` da metade alta** (`case 0x306`): o seletor de metade vai cru para o campo de byte do Maxwell. É defeito
  preexistente, mas barulhento: o frontend lança "Invalid U16 selector 1", o pipeline não é criado e a recusa aparece no
  log; não erra em silêncio. Nenhum programa aceito do zip passa por ele (verificado: nenhum aceito parou nesse erro no
  `ir_drv`). Grau da semântica (metade, não byte): *hipótese forte* (a checagem de hoje já limita o seletor de 16 bits a 0 e
  1, e o Eglantine multiplica por 2).
- **Alvos de `BRX` da captura em gráficos com cabeçalho** (`program_capture.h`, `ResolveCaptureIndirectBranches`): para
  `…114ed26900` (cabeçalho `0x80`), a captura dá os alvos 911, 935 e 980, `(palavra - 0x80) / 16`. O CFG do Maxwell
  resolve 919, 943 e 988, `palavra / 16` (`NativeProgramAddress`). Os blocos que começam logo depois de um `BRA`
  incondicional e do próprio `BRX` são 919, 943 e 988, o que indica que o CFG está certo e a captura erra por
  `cabeçalho / 16` (*hipótese*, leitura de um programa). Efeito possível: a extensão da captura além do primeiro `EXIT`, as
  tabelas do frontend nativo (`EDEN_NATIVE_FRONTEND`) e os `.txt` do dump. O caminho padrão não usa esses alvos para
  traduzir. Fica para o planejador.

**Não rodou:** SPIR-V e jogo; comparação com Fritchii e Lichii (só o Eglantine foi lido, sem compilar); os 13 programas em
`tests.exe`; `msvc-check` (nenhum código no `dev`).

### S15.17 B3, handle por `Phi` com um braço de ponto flutuante: levantamento e desenho curto (planejador, 2026-11-12; rascunho para revisão; sobre `1cb859b`)

Levantamento por subagente (sonda `native-texture-handle-probe` numa cópia fora do repositório, com duas mudanças: baixa
os `.bin` de `BRX` com `LowerToMaxwell` e serve as palavras do `.txt` como o cbuf das tabelas de desvio). Grau: **relato
de execução do subagente**; o planejador leu `buffer_texture.h`, `FindForUse`, e o `texture_pass.cpp` do Fritchii.

**Problema (relato, com a leitura do código conferida).**
- **A sonda como está não vê estes programas:** sobre os `.ash` do dump de 2026-11-10 dá 868 de 868 aceitos. Os
  recusados são programas de fragmento **com desvio indireto** (`…_brx_stage4.bin` e `.txt`); com as tabelas de desvio
  zeradas o CFG sai outro e a prova passa. Com as tabelas reais: 1.117 programas, **11 recusados com a mensagem do log**
  (`Unresolved buffer-backed texture expression Phi after 0 references (1 recovered origins; …)`), todos de estágio 4.
  O log de hoje tem 15 combinações; o dump é de dois dias antes (*não se casou chave a chave*).
- **São os programas que amostram a sombra:** cada um tem 25 usos recusados, todos amostras, com
  `BindlessImageSampleDrefImplicitLod` (comparação de profundidade) em todos; o handle é **o da tabela da forma A**
  (`cb0+1312`, passo 96, campo 0). *Hipótese forte:* é o filtro da sombra; o S13d destravou a tabela, e estes são os
  consumidores dela que continuam fora.
- **A forma:** a raiz é uma cadeia de `Phi` (3 a 5 níveis) em que todos os braços são o mesmo valor `H` (o handle, que
  `Track` resolve: "1 recovered origins"), menos um, `G`, que é um **temporário de ponto flutuante**
  (`BitCastU32F32(FPFma32/FPAdd32 …)`) definido no corpo do laço da sombra: reuso de registrador pelo compilador do jogo.
- **Onde cai** (`buffer_texture.h`, `Tracker::FindForUse`): `collect` aceita `G` como aresta inválida (um braço que
  não é origem), e depois `ControlFlowReachability::ExcludesEdge(from, to)` **não consegue provar** que essa aresta não
  chega ao uso: `FindForUse` devolve vazio e `MakeInst` lança. Não é estouro de limite do provador (21 a 35 variáveis).
  **Por que a prova falha não foi determinado** (*hipótese:* a correlação passa pelo seletor do `BRX` e pelas variáveis
  de goto). 9 programas têm 1 aresta inválida por uso; 2 têm até 16, com parte dos usos provável e parte não.
- **Forks:** Fritchii `fritchii-v5.8.4`, Eglantine e Lichii têm o mesmo `texture_pass.cpp` neste ponto: sem prova, o
  `Phi` vira **o primeiro braço definido** (preferindo o embaralhado), "aproximação" declarada por eles. Resolveriam
  estes programas pegando `H`.

**Mecanismo.** Em `FindForUse`, cada aresta inválida passa a guardar **o valor do braço** (já sem os `BitCast`, como
`collect` o vê). Na verificação final, uma aresta cuja prova de exclusão falha é **aceita mesmo assim se o valor do braço
é do tipo `F32`** (resultado de uma instrução de ponto flutuante). Qualquer outro braço não excluído continua
recusando, como hoje.
- **Por que é defensável:** um handle é uma palavra inteira lida de uma tabela; um resultado de aritmética de ponto
  flutuante não pode ser um handle válido. Se esse braço chegasse ao uso, o console amostraria com lixo; o programa do
  jogo não faz isso, o braço só existe porque o registrador foi reusado. É mais estreito que a regra dos forks (que
  pegam um braço sem olhar o tipo).
- **Por que ainda é mitigação (4.1):** não há prova de que o braço não executa. *Evidência:* os 11 programas e as 15
  recusas por sessão (S13.46, S13.49). *Relaxado:* a exigência de prova, só para braço `F32`. *Padrão:* aceitar, porque
  é o que faz os programas da sombra rodarem; o exato (consertar a prova de alcance para o CFG com `BRX`) não existe e
  a causa da falha é desconhecida. *Como voltar:* reverter o commit; não há forma exata selecionável. *Rastro:*
  contador novo na linha `[BufferTexture] handles resolved` (`float arms accepted without an exclusion proof N`) e no
  texto de recusa, ao lado dos outros. *O que derrubaria:* sombra errada ou amostra de lixo num passe que use estes
  programas; um programa em que o braço `F32` seja alcançável de fato.
- `NATIVE_TRANSLATOR_SALT` **sobe**: o caminho comum de `FindForUse` muda, e um programa hoje aceito com outra forma
  não muda de saída, mas a contagem que vai na mensagem muda; e programa recusado não fica em cache (não é necessário
  por isso, sobe por prudência barata). *O revisor pode pedir para não subir.*

**O que não muda.** Braço não excluído que seja inteiro (outra tabela, palavra de cbuf, carga de storage, constante,
`Undefined`): recusa. Origens em blocos donos diferentes, tabelas diferentes, ciclos: recusa (`collect` como está).
`Find` e `FindRaw` (o caminho sem uso): como estão. A prova continua sendo tentada primeiro; a aceitação por tipo só
entra quando ela falha.

**Ferramenta (commit próprio, antes).** `tools/native-texture-handle-probe` passa a ler também os
`…_brx_stage<N>.bin` com o `.txt` das tabelas, para que estes programas apareçam na sonda. O layout das tabelas no cbuf
(o subagente as concatenou a partir do deslocamento 0 do banco 1, **inferido**) tem de ser conferido contra o que o
emulador faz em execução (`shader_environment.cpp`, o bloco dos desvios indiretos) antes de valer; a entrega diz como
conferiu. Sem isso o T3 não existe.

**Testes (5.3).**
- **T1** (`native_shader.cpp`, junto de `Texture Phi specialization` e dos casos de `FindForUse`): um CFG pequeno em
  que o uso recebe `Phi(H, G)` com `G` resultado de `FPAdd32` atrás de `BitCastU32F32`, numa forma em que a prova de
  exclusão **falha** (o caso tem de conferir que falha, senão não testa a regra nova): resolve para a tabela de `H`,
  e o contador novo conta 1.
- **T2, recusas mantidas** (mesmo CFG, trocando `G`): `LoadStorage32` de outro lugar; palavra de cbuf; constante;
  `BitCastU32F32(BitCastF32U32(LoadStorage32))` (inteiro por trás de dois casts); `Undefined`; segundo braço `H'` de
  outra tabela. Todos continuam recusados com a mensagem de hoje.
- **Mutações:** aceitar qualquer braço não excluído; aceitar pelo tipo **antes** de despir os casts; não contar.
- **T3, dump:** a sonda nova sobre o dump de 2026-11-10: os 11 passam do `TexturePass`; nenhum outro programa muda de
  resultado (1.104 aceitos continuam aceitos; as 2 recusas de lowering continuam).
- `ir_suite.sh` nos casos da área, caso a caso contra a base; `msvc-check`. Windows: Ocarina, cabana: **sombras**;
  a linha de recusas de pipeline por sessão sem a classe do `Phi`; o contador novo; FE e Bananza abrindo (o caminho é
  comum; neles o contador deve ficar em zero).

**Aproveitar a obra (4):** nada de `perf-ledger.md` 6 e 7 cai neste ponto do rastreador.

**Classe:** contrato (muda o que o rastreador de handles aceita, num caminho que o FE usa). **Pare se:** o caso mínimo
de T1 não conseguir reproduzir a falha da prova sem `BRX`; a conferência do layout das tabelas mostrar que os 11 não
são recusados com as tabelas certas.

### S15.18 B2b: conferência do rascunho S15.16 e posição do planejador nas perguntas em aberto (planejador, 2026-11-12; sobre `1c1183b`)

O rascunho é do codador (S15.16, com protótipo em `tempo-s15b2b` `e135888`). O planejador leu o rascunho e conferiu por
leitura `control_flow.cpp` (`CFG::AnalyzeInst`: `SSY`/`PBK` empilham, `SYNC`/`BRK` desviam pelo topo da pilha do bloco);
**não rodou** o protótipo nem os comparadores. Vai ao revisor como está, com estas posições; o fechamento sai depois do
parecer.

- **Pergunta 1, política ou padrão:** política L4 `barrier_noop_fallback=on|off`, **padrão `on`**. É mitigação
  declarada (4.1): o segundo modo depende de o SPIR-V reconvergir as lanes no merge estruturado em formas que o primeiro
  modo não provou (pergunta 3 do rascunho: 3 agregações de atômico por warp que atravessam um escopo). `off` é o
  comportamento de hoje (recusa) e fica selecionável para o A/B de imagem. O padrão é o que roda (4.1, "na dúvida, o
  rápido"); a rodada do Ocarina decide se fica. O doc da chave diz que o cache de shaders em disco tem de sair do lugar
  ao trocar o modo (pipeline aceito num modo fica no cache).
- **Pergunta 2, quais recusas abrem o segundo modo:** as duas de S15.15. **"native unclosed reconvergence scope" fica
  de fora por ora, mas tem amostra:** o Bananza teve 22 dessas recusas na partida de `d89f3c5` (S13.46). Não há dump
  do Bananza no repositório; entra quando houver (pedido ao usuário), com os programas dele no comparador, porque o
  Bananza é o jogo que mais usa o primeiro modo.
- **Pergunta 3, `WARPSYNC` solto:** `MEMBAR` sempre, como no protótipo (ordem de memória a mais é o lado seguro).
- **Pergunta 4, `I2F.U16` da metade alta e `LDC` de largura 2:** vão juntos, **cada um em commit próprio antes do
  segundo modo**, com teste de valor; sem eles os 9 computes não passam. São correções exatas, fora da política.
- **`cfg_cmp` e `hash.cpp`:** entram em `tools/native-lowering-diff/` como ferramentas de investigação (linha em
  `tools/README.md` e em `AGENTS.md` 6), porque são o que sustenta "programa aceito não muda".
- **Achado fora do escopo (alvos de `BRX` da captura em gráficos com cabeçalho, `program_capture.h`):** aberto em
  `handoff-planner.md` 6, prioridade baixa (o caminho padrão não usa esses alvos para traduzir); **afeta os `.txt` do
  dump**, que a sonda do B3 passa a ler (S15.17): o codador confere isso junto da ferramenta do B3.
- **Ordem:** B3 (S15.17) continua à frente; o B2b fecha e vai ao codador logo depois.

### S15.19 Parecer do desenho B3 sobre `fbc8be5` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] aberto: S15-B2.** Peça: S15.17, só desenho; nenhuma implementação aprovada aqui.

**Verificado por leitura:** `FindForUse` tenta `Find` antes de coletar origens, despe casts, exige a mesma origem/base
no mesmo dono e só aceita arestas inválidas se `ExcludesEdge` as excluir. Preservar esse caminho antes da mitigação
é correto. Guardar o valor de cada braço inválido permite distinguir a hipótese nova sem relaxar braços inteiros,
origens divergentes ou ciclos. Porém, o tipo não dá a garantia semântica usada para justificar essa distinção.

- **[B] S15-B2 — F32 não exclui um handle válido, mesmo após despir casts.** A afirmação de S15.17 “um resultado de
  aritmética de ponto flutuante não pode ser um handle válido” é falsa. Sonda nova de representação IEEE, `g++ -O2`:
  `FPAdd32(1.0f,0.0f)` tem bits `0x3f800000`; no empacotamento normal de `TexturePair`, isso é TIC 0 e TSC 1016,
  válido se os limites incluírem essas entradas. O produtor continua sendo uma soma F32 depois de retirar o bitcast.
  Os bits podem designar outra textura real; o tipo não prova lixo, reuso morto de registrador nem exclusão da aresta.
  **Fecha quando:** o contrato deixa de alegar impossibilidade por tipo e declara o efeito real da mitigação:
  se a aresta executar, ela pode substituir **inclusive um handle válido** pela origem H, com amostra diferente.
  Definir explicitamente como esse caso é tratado e o que o faz recuar; incluir no desenho um caso de braço F32
  aritmético alcançável com bits de handle válido, além de T1/T2, que discrimine o comportamento escolhido.
  Pode continuar uma heurística declarada, se o planejador assumir esse relaxamento e seu rastro em 4.1; não se
  exige resolver a prova de alcance nesta rodada. Só trocar a frase por “o programa não faz isso” não é evidência.

- **[D] S15-D5 — prefiro política selecionável ao rollback por revert.** O contador mostra uso da heurística,
  mas não permite isolar uma regressão no FE/Bananza no mesmo executável. Uma política L4 que preserve a recusa
  atual quando desligada permite o A/B e tem destino explícito; padrão ligado no dev é decisão possível de 4.1,
  com imagem ainda devida antes do main. Se dispensar a chave, registrar no fechamento o motivo e o método de
  isolar o efeito. A aceitação só por `Type::F32` também abrange produtores além de FPAdd/FPFma: delimitar se esse
  é mesmo o alcance escolhido, em vez de chamar todo F32 de resultado aritmético conhecido.

**Ferramenta/BRX:** a exigência de conferir o layout antes de T3 é necessária. `shader_environment.cpp` escreve
`branch`, palavras e alvos separadamente; não estabelece que os cbufs sejam concatenados no banco 1 a partir de 0.
O protótipo B2b usa o tracker Maxwell para obter banco/offset de cada BRX (`tables.h`, `FillTables`), referência útil
para a ferramenta. Conferir também base/cabeçalho e alvos, porque o achado de S15.18 afeta o txt. Até isso acontecer,
1.117/11 e a associação às sombras são relato condicionado/hipótese, não prova reproduzida nesta revisão.
**Sal:** subir é conservador e aceitável; não muda o formato. Se a única mudança for aceitar programas antes
recusados, o contador sozinho não exige invalidação, mas a subida barata evita ambiguidade de versão. Não justifica
confundir política com identidade de cache: se houver seleção, conferir também a troca de modo.
**Rodou:** leitura do desenho, coletor/prova, empacotamento e origem das tabelas; sonda nova de representação,
1 cenário / 3 asserções; `git diff --check`. **Não rodou:** harnesses, mutações, sonda do corpus, IR, SPIR-V ou jogo:
desenho, sem implementação; nenhuma execução relatada repetida. **Fora do desenho:** nada.

### S15.20 Parecer do desenho B2b sobre `fbc8be5` (revisor, 2026-11-12)

**Veredito: aprovado como mitigação declarada. [B] abertos: nenhum.** Peças: S15.16 e S15.18; protótipo `e135888`
lido no branch `tempo-s15b2b`, sem incorporá-lo ao dev. Não é aprovação do diff do protótipo.

**Verificado por leitura:** no nosso CFG Maxwell, SSY/PBK empilham e SYNC/BRK podem efetivamente desviar para o alvo
do token; `AddLabel` reutiliza o primeiro bloco/pilha já criado. Portanto, “não muda fluxo por thread” não é uma
propriedade desses opcodes Maxwell isolados. É a hipótese sobre a substituição das barreiras **nativas** e a prova
que o primeiro modo fazia para ligar essa substituição ao fluxo do jogo. Retirar todos os tokens evita a pilha
incompatível nesse CFG; não prova que o resultado conserve a semântica coletiva do programa nativo.

A seleção pelo primeiro modo antes do fallback preserva o mecanismo dos programas que ele aceita; limitar o retry
às duas recusas nomeadas e manter as outras recusas é apropriado. O enum, os metadados de motivo/offset e o log
propostos tornam o relaxamento visível. A política L4 com `on` padrão no dev é aceitável sob a decisão de 4.1 e com
`off` preservando a recusa anterior; não é promoção a exato. LDC.U16 e seletor alto de I2F em commits próprios são
correções separadas: o leitor Maxwell usa seletor de byte 0/2 para U16, enquanto a forma nativa usa metade 0/1.
Os testes de valor propostos têm de conferir ambas, sem abrir larguras 1/3 sem amostra.

- **[D] S15-D6 — arestas iguais não provam grupos ativos iguais.** O comparador colapsa barreiras e fecha arestas
  sobre instruções predicadas, sem conservar uma equivalência de condições/valores por lane. As 488 comparações
  sustentam a observação limitada do corpus, não uma prova geral. Os 1.002 hashes de emissão sustentam preservação
  de palavras nos programas/flags medidos; o fallback somente após recusa é a garantia estrutural complementar.
  Não estender nenhuma dessas contagens a correção dos 13 novos ou equivalência de operações de warp.
- **[D] S15-D7 — corrigir o comparador antes de promovê-lo a ferramenta.** Em `cfg_cmp.cpp`, `ga` e `gb` são
  `const auto`, depois seus sets são alterados por `const_cast<Graph&>(...).edges = ...`. Modificar objeto realmente
  const é UB (AGENTS 5.2). Remover isso ao integrar a ferramenta e validar seu controle/mutações; as contagens do
  protótipo ficam como relato com essa limitação, não certificação. O desenho do mecanismo não depende desse UB.
- **[D] S15-D8 — cache faz parte do protocolo do A/B.** `FileEnvironment` guarda código baixado e considera stale
  pelo sal; `Analyze` não inclui hoje `barrier_noop_fallback`. O procedimento de S15.18 de retirar o cache ao trocar
  o modo é necessário enquanto não houver identidade/invalidação por política. Conferir explicitamente on→off com
  cache quente na revisão do diff: não anunciar recusa efetiva em off com pipeline noop antigo ainda utilizável.
  Incluir esse procedimento no roteiro, além do doc da chave; o sal sem mudança de versão não isola dois modos.
- **[D] S15-D9 — MEMBAR não é espera/reconvergência de lanes.** Emiti-lo no WARPSYNC pode conservar ordem de memória,
  mas “mais ordem é seguro” não prova o SHFL posterior. O backend usa `OpGroupNonUniformShuffle`, cujo valor depende
  do grupo ativo. As três agregações com VOTE antes do escopo e SHFL depois continuam o ponto principal a validar;
  ausência de BREAK entre eles não prova que o estruturador reconvirja as mesmas lanes. Incluir na validação um
  caso de líder que faz o atômico sozinho e cujo resultado é lido pelas outras lanes, além dos testes de CFG.
  Na rodada real, observar saídas/luzes e não apenas ausência de recusa; a hipótese sobre TEX/derivadas implícitas
  dos quatro fragmentos também permanece. O risco está declarado no fallback, não igualado ao primeiro modo.

**Perguntas de S15.18:** política on/off e padrão on aceitos como acima; só as duas recusas; MEMBAR sempre aceito
como parte da mitigação, sem alegação de reconvergência; LDC/I2F separados antes do fallback, com seus testes.
O mecanismo de tokens não é descartado dos programas aceitos. A imagem e o A/B no Ocarina, e regressão de imagem
no Bananza, continuam devidos antes de main. O cache deve seguir o protocolo da política.
**Rodou:** leitura de rascunho/posição do planejador, diff do protótipo, CFG/stack/AddLabel, comparadores/tabelas,
backend de shuffle e cache; `git diff --check`. **Não rodou:** protótipo, comparadores, corpus, harnesses, mutações,
IR, SPIR-V ou jogo; contagens de S15.16 são relatos não repetidos. **Fora do desenho:** UB da ferramenta (D7),
encontrado ao conferir a força das medidas. Alvos da captura BRX já encaminhados continuam com o planejador.

### S15.21 B3, handle por `Phi` com braço de ponto flutuante: desenho fechado (planejador, 2026-11-12; sobre `5f8e55a`)

Substitui S15.17 como o que o codador lê (o levantamento e os forks ficam lá). Incorpora o parecer S15.19.

- **Problema (relato do subagente, leitura do planejador em `buffer_texture.h`, `Tracker::FindForUse`):** nos programas
  de fragmento com `BRX` que amostram a tabela da forma A com comparação de profundidade, o handle chega por uma cadeia
  de `Phi` em que todos os braços são a origem `H`, menos um, resultado de `FPFma32`/`FPAdd32` atrás de
  `BitCastU32F32`. `ExcludesEdge` não consegue excluir a aresta desse braço; `FindForUse` devolve vazio e o pipeline é
  recusado (15 combinações por sessão, S13.46 e S13.49).
- **Retirado (S15-B2, aceito):** "um resultado de ponto flutuante não pode ser um handle válido" é falso (os bits de
  `1.0f` são TIC 0 e TSC 1016). O tipo não prova nada sobre o braço. O que segue é **heurística declarada**.
- **Mecanismo, três commits nesta ordem:**
  1. **Ferramenta.** `tools/native-texture-handle-probe` lê também os `…_brx_stage<N>.bin` com o `.txt`. O banco e o
     deslocamento de cada tabela de `BRX` no cbuf saem **do rastreador do Maxwell**, como no protótipo do B2b
     (`tempo-s15b2b`, `tools/native-lowering-diff/s15b2b-proto/tables.h`, `FillTables`), não da concatenação que o
     subagente inferiu; confere-se também a base, o cabeçalho e os alvos (o achado de S15.16, "Fora do escopo", afeta
     o `.txt`). A entrega diz quantos programas a sonda recusa com `Phi` **depois** dessa correção; se não forem os
     11 (ou forem outros), **pare e reporte antes do commit 2**.
  2. **Política L4** `texture_handle_float_arm` (`core/policy_registry.h`), modos `accept` (**padrão**,
     `experimental`) e `refuse` (`compat`: o de hoje). `docs/env-switches.md` no mesmo commit, dizendo que o cache de
     shaders em disco tem de sair do lugar ao trocar o modo (o sal não distingue os modos).
  3. **A heurística.** Em `FindForUse`, cada aresta inválida guarda o valor do braço (já sem os `BitCast`). Com a
     política em `accept`, uma aresta cuja exclusão **falha** é aceita se o produtor do braço está na **lista
     fechada** `FPAdd32`, `FPMul32`, `FPFma32` (os produtores vistos; qualquer outro produtor `F32` continua recusando
     até haver amostra). O handle resolvido é o da origem `H`. Contador `float arms accepted without an exclusion
     proof N` na linha `[BufferTexture] handles resolved` e no texto de recusa. `NATIVE_TRANSLATOR_SALT` sobe.
- **Mitigação declarada (4.1; S15-B2 e S15-D5).** *Evidência:* as 15 recusas por sessão e os 11 programas do dump.
  *O que fica relaxado, dito pelo efeito:* se a aresta do braço de ponto flutuante **executar**, o programa amostra a
  textura da origem `H` em vez da que os bits do braço designariam, **inclusive se esses bits forem um handle
  válido**; a amostra sai diferente do console, sem aviso em execução. *Padrão `accept` e por quê:* é o que faz os
  programas que amostram a sombra traduzirem, e os forks de referência fazem mais que isso (pegam o primeiro braço
  definido, qualquer que seja). *Como voltar:* `EDEN_POLICY=texture_handle_float_arm=refuse` (a recusa de hoje), com
  o cache fora do lugar. *Rastro:* a linha `[Policy] effective` e o contador. *O que derrubaria:* sombra ou textura
  errada num passe destes programas que suma com `refuse`; um programa em que o braço seja alcançável de fato. *O
  exato:* consertar a prova de alcance no CFG com `BRX` (causa da falha desconhecida); fica em aberto.
- **Dono, thread e lifetime:** não muda (tradução).
- **Não muda:** `Find`, `FindRaw` e a ordem (a prova continua sendo tentada primeiro); braço não excluído que seja
  inteiro, carga, palavra de cbuf, constante, `Undefined` ou `F32` fora da lista: recusa; origens de tabelas ou donos
  diferentes, ciclos: recusa. Com `refuse`, tudo como hoje.
- **Testes:**
  - **T1:** CFG pequeno com `Phi(H, BitCastU32F32(FPAdd32(...)))` em que a prova de exclusão falha (o caso confere que
    falha): com `accept` resolve para a tabela de `H` e conta 1; com `refuse` é recusado com a mensagem de hoje.
  - **T1c (S15-B2):** o mesmo CFG com o braço `FPAdd32(1.0f, 0.0f)` (bits `0x3f800000`, um handle válido) numa aresta
    **alcançável**: com `accept` o uso resolve para `H`, e a asserção diz no comentário que o console amostraria o
    handle do braço; é o comportamento escolhido, fixado para não mudar em silêncio.
  - **T2, recusas mantidas com `accept`:** braço `LoadStorage32`; palavra de cbuf; constante; inteiro atrás de dois
    casts; `Undefined`; `H'` de outra tabela; `FPNeg32` e `FPMax32` (F32 fora da lista).
  - **Mutações:** aceitar qualquer braço não excluído; aceitar qualquer produtor `F32`; decidir pelo tipo antes de
    despir os casts; não contar; ignorar a política.
  - **T3:** a sonda do commit 1 sobre o dump de 2026-11-10: os programas recusados por `Phi` passam do `TexturePass`
    com `accept`; nenhum outro muda de resultado.
  - `policy-harness` com a política nova; `ir_suite.sh` nos casos da área, caso a caso contra a base; `msvc-check`.
- **Medidas e validação:** Windows, Ocarina, cabana, cache de shaders fora do lugar: **sombras**; recusas de pipeline
  por sessão sem a classe do `Phi`; o contador; uma partida com `refuse` para o A/B de imagem. FE e Bananza abrindo
  com o contador em zero.
- **Deixas do revisor:** S15-B2: aceito (acima; T1c). S15-D5: incorporada (política; lista fechada de produtores).
  Ferramenta/`BRX`: incorporada (commit 1 e o "pare"). Sal: sobe.
- **Pare se:** o commit 1 mudar o conjunto dos recusados; algum dos recusados tiver produtor fora da lista; o caso
  mínimo de T1 não reproduzir a falha da prova.

### S15.22 B2b, segundo modo do lowering (barreira como no-op): desenho fechado (planejador, 2026-11-12; sobre `5f8e55a`)

- **O desenho é S15.16 (seções 1 a 3) com as posições de S15.18**, aprovado em S15.20 como mitigação declarada. O
  codador lê os três e este acréscimo. Protótipo de partida: `tempo-s15b2b` `e135888`.
- **Commits, nesta ordem:** (1) `LDC` indexado de largura 2 (`case 0xb82`), teste de valor; (2) seletor do `I2F` de
  16 bits (`case 0x306`: metade nativa 0/1 vira byte 0/2 do Maxwell), teste de valor das duas metades; larguras 1 e 3
  do `LDC` continuam recusadas; (3) política L4 `barrier_noop_fallback=on|off`, padrão `on`, com `env-switches.md`;
  (4) o segundo modo (`enum`, pareamento nativo conferido, `MEMBAR` no `WARPSYNC` cheio, retry **só** nas recusas
  "native barrier cancellation exit path" e "native barrier cancellation mode", `barrier_noop_mode`, contagem, recusa
  do primeiro modo guardada, linha `LOG_INFO` por programa em `shader_environment.cpp`); (5) `cfg_cmp` e `hash.cpp` em
  `tools/native-lowering-diff/`, com linha em `tools/README.md` e em `AGENTS.md` 6.
- **Mitigação declarada (4.1):** *evidência:* os computes recusados em toda partida (S13.49) e os 13 programas do zip.
  *Relaxado:* a reconvergência das lanes nos programas que o primeiro modo recusa não é provada; `MEMBAR` conserva
  ordem de memória, **não** é espera de lanes (S15-D9). *Padrão `on`:* faz os programas rodarem; `off` é a recusa de
  hoje. *Rastro:* `[Policy] effective`, a linha por programa e a contagem. *O que derrubaria:* luz, sombra ou
  deslocamento de atômico errados que somem com `off`.
- **Deixas do revisor:**
  - **S15-D6: incorporada.** O relato e os comentários não chamam "mesmas arestas" de prova: é observação do corpus; a
    garantia estrutural é o retry só depois da recusa (T1 e T3 de S15.16).
  - **S15-D7: incorporada.** `cfg_cmp.cpp` perde o `const_cast` sobre objeto `const` antes de entrar no `dev`; o
    controle e as mutações do comparador rodam de novo e as contagens são relatadas de novo (488 e 1.002 passam a ser
    as da ferramenta corrigida).
  - **S15-D8: incorporada.** `env-switches.md` e o roteiro do Windows dizem que o cache de shaders em disco sai do
    lugar ao trocar o modo; a entrega confere `on` → `off` com cache quente e diz o que acontece (se o pipeline do
    segundo modo continuar utilizável em `off`, isso vai escrito no doc da chave como limite, não escondido).
  - **S15-D9: incorporada.** Caso novo no executor de warp: um líder (`VOTE` antes do escopo) faz o atômico sozinho
    dentro do escopo e as outras lanes leem o resultado por `SHFL` depois do join, no segundo modo; o esperado vem da
    semântica nativa. Se o executor não modelar a forma, a entrega diz o que ficou sem cobertura.
- **Testes e medidas:** T1 a T5, mutações e corpus de S15.16; o caso de S15-D9; `policy-harness`; `msvc-check`.
  Windows: Ocarina, cabana e campo, cache fora do lugar: luzes e sombras, recusas de compute por chave (as duas chaves
  de S13.49 somem), a linha por programa; uma partida com `off`. **Bananza até a caverna**: imagem igual e nenhuma
  linha do segundo modo além das esperadas (é o jogo que mais usa o primeiro modo).
- **Pare se:** um programa aceito hoje mudar de saída; o comparador corrigido der contagem diferente da relatada; o
  caso de S15-D9 falhar (aí o segundo modo não entra como padrão sem decisão do planejador).

### S15.23 Relato: B3 parado depois do commit 1, porque 8 dos 11 braços não excluídos vêm de fora da lista fechada (codador, 2026-11-12; `343e797..185ba38`)

**Parei por:** "Pare se" de S15.21, segunda condição. Entrou só o commit 1 (ferramenta). Política e heurística (commits 2 e
3) não foram escritas.

**Commit 1, `185ba38`** (`tools/native-texture-handle-probe`, `brx_tables.h` e `probe.cpp`). A sonda lê também os
`…_brx_stage<N>.bin` com o `.txt`:
- baixa o código nativo com o `LowerToMaxwell` real e o dispõe como `shader_environment.cpp` (cabeçalho zerado, mapa de
  endereços depois do código);
- serve as palavras de cada tabela no banco e no deslocamento que o rastreador do Maxwell (`TrackIndirectBranchTable`) acha
  para aquele `BRX`, que é a resposta do ambiente do jogo em execução. Não usa a concatenação a partir do zero que o
  subagente inferiu.

**Conferência (medido, uma execução sobre o dump de 2026-11-10, `docs/dumps/2026-11-10-ocarina-cena3d`):**
- 1.122 programas: 868 `.ash` e 254 `brx` (249 de estágio 4 e 5 de compute). Os 5 computes e 2 cópias recusam no lowering
  pela barreira (B2b).
- 294 tabelas, todas achadas pelo rastreador.
- **11 recusados com `Unresolved buffer-backed texture expression Phi`**, o mesmo número do levantamento. Todos são
  `brx_stage4`, com 25 usos cada, todos `BindlessImageSampleDrefImplicitLod` sobre a tabela da forma A (`cb0+1312`,
  passo 96): `…114c4aa000`, `…114c4da800`, `…114dcdd400`, `…114ed26900`, `…11501b8700`, `…1151fb3a00`, `…115607a700`,
  `…115609a800`, `…11573f1000`, `…1159b29d00`, `…1159b80a00`.
- Os outros 102 recusados param no tamanho da tabela, uma palavra de cbuf que o dump não tem (como nos `.ash`); 1.002
  aceitos.

**O produtor do braço não excluído (medido; cópia instrumentada de `buffer_texture.h` fora do repositório, que imprime,
para cada aresta que `ExcludesEdge` não exclui, o opcode do braço já sem os `BitCast`):**

| Programas | Produtor do braço | Na lista de S15.21? |
| --- | --- | --- |
| 8 (`…114c4aa000`, `…114c4da800`, `…114dcdd400`, `…114ed26900`, `…1151fb3a00`, `…115607a700`, `…1159b29d00`, `…1159b80a00`) | `BindlessImageSampleDrefImplicitLod`: o resultado de uma amostra de profundidade | não |
| 3 (`…11501b8700`, `…115609a800`, `…11573f1000`) | `FPFma32` | sim |

- Nos 8, o registrador que leva o handle a uma amostra é o mesmo que recebe o resultado de uma amostra num outro caminho.
  *Hipótese:* o laço do filtro de sombra, em que o destino do `TEX` reaproveita o registrador do handle. O braço é um
  `F32` (o resultado do `Dref` é um float), mas não é aritmética.
- A heurística de S15.21 resolveria só os 3 programas de `FPFma32`. Os 8 continuariam recusados.

**Achado na conferência dos alvos (medido; leitura dos 254 `.bin`):**
- Nas 294 tabelas, os alvos do `.txt` são `(palavra − base)/16`, e em nenhuma são `palavra/16`. O CFG do Maxwell, em
  execução, desvia para `palavra/16`, porque `NativeProgramAddress` usa o endereço como índice nativo.
- Dos 949 alvos distintos, os `palavra/16` começam todos logo depois de uma instrução que não segue adiante (`BRA`,
  `BRX`, `EXIT` ou `RET` incondicional), e 303 são a instrução logo depois do próprio `BRX`. Os `(palavra − base)/16` caem
  no meio de um bloco em 934 de 949.
- **O runtime está certo; quem erra por `cabeçalho / 16` é a captura** (`program_capture.h`,
  `ResolveCaptureIndirectBranches`, que tira a base). Isso confirma a hipótese de S15.16, "Fora do escopo".
- A sonda segue o runtime. O que a captura usa com esses alvos: a extensão do programa além do primeiro `EXIT`, as
  tabelas do frontend nativo (`EDEN_NATIVE_FRONTEND`) e o `.txt` do dump. Não toquei; fica para o planejador abrir
  como item.

**O que o planejador precisa decidir** (não escolhi):
- incluir as amostras na lista fechada, o que muda o argumento da mitigação: o braço passa a ser o valor de uma amostra;
- entregar só os 3 programas de `FPFma32` com a lista como está;
- ou voltar ao exato: entender por que a prova de alcance falha nesses CFG com `BRX`.

**Verificação:** a sonda roda. Não há código de produção nesta entrega, então não há mutação nem `msvc-check`.

```text
Item: S15 B3. Commits: `343e797..185ba38` (1 commit: a ferramenta). Relato: `native-shader-gaps.md` S15.23.
Harnesses: nenhum (ferramenta de investigação; sonda sobre o dump de 2026-11-10: 1.122 programas, 11 recusados por Phi).
Mutações: nenhuma (sem código de produção).
msvc-check: não rodou (só tools/).
Não compilou na nuvem: nenhum.
Só o Windows confirma: nada desta entrega.
Custo esperado: nenhum caminho tocado.
Lacunas locais decididas: estágio pelo cabeçalho (0 = compute) e pelo dígito do nome.
Parei por: "Pare se" de S15.21 — 8 dos 11 recusados têm o braço produzido por BindlessImageSampleDrefImplicitLod, fora da lista fechada.
```

### S15.24 Relato: B2b, segundo modo do lowering (barreira como no-op), com `LDC.U16` e o seletor do `I2F` (codador, 2026-11-12; `6f12e66..d8612a6`)

Cinco commits, na ordem de S15.22. Partida: o protótipo `e135888` (`tempo-s15b2b`), reescrito.

1. **`d852da7`, `LDC` indexado de largura 2** (`case 0xb82`). A largura 2 (`U16`) é repassada ao campo de tamanho do
   Maxwell, que tem a mesma numeração; 1 e 3 continuam recusadas.
   - Teste `Native indexed constant load reads an unsigned half and keeps refusing the signed widths`: valor (`0xf678`
     de uma palavra `0x1234f678`) e recusa das larguras 1, 3, 6 e 7.
   - A máquina escalar do teste ganhou `GetCbufU16`.
2. **`b3166a9`, seletor do `I2F` de 16 bits** (`case 0x306`): a metade nativa 0/1 vira o byte 0/2 do Maxwell; o caso de
   8 bits não muda.
   - Teste `Native half float conversions select both halves, signed and unsigned`: as duas metades, com e sem sinal,
     numa palavra em que cada metade tem o bit de sinal ligado.
   - A máquina ganhou `ConvertF32S32`.
3. **`dcc1ef5`, política L4 `barrier_noop_fallback`**: `on` (padrão, `experimental`, com a nota da mitigação) e `off`
   (`compat`, a recusa de antes); sem apelido.
   - `env-switches.md` no mesmo commit, com o protocolo do cache.
   - Caso `policy barrier_noop_fallback: …` e a cadeia das linhas efetivas dos casos existentes, que agora terminam na
     sexta política.
   - Cinco mutações novas no `policy-harness/mutants.py`.
4. **`92dff5e`, o segundo modo** (`lower_to_maxwell.h`, `shader_environment.cpp`).
   - `enum class BarrierMode { Tokens, NoOp }` em `LowerToMaxwellPass`. No `NoOp`:
     - `BSSY`/`BSYNC`/`BREAK` não emitem nada;
     - o pareamento nativo é conferido com as mensagens do primeiro modo; um `BREAK` de token fechado recusa com
       "native barrier cancellation scope";
     - o `WARPSYNC` de máscara cheia vira o `MEMBAR` que o primeiro modo emite no join externo.
   - `LowerToMaxwell` ganhou o argumento `barrier_noop_fallback` (falso por padrão): só com ele, e só depois de uma das
     duas recusas, roda o `NoOp`. O resultado leva `barrier_mode`, `barrier_noops` e a recusa do primeiro modo
     (`token_refusal`, `token_refusal_offset`).
   - `shader_environment.cpp` passa `Core::Policy::Session().barrier_noop_fallback` e loga uma linha por programa:
     `ampere frontend: key=… lowered in the barrier no-op mode: N barrier instructions dropped or made memory barriers
     (barrier no-op mode, policy barrier_noop_fallback=on; the token model refused instruction 0x…: …); lane
     reconvergence there is not proven`. Quando o segundo modo também recusa, a exceção leva o mesmo sufixo.
   - **Lacuna local:** o padrão do argumento é falso, para que os outros chamadores (ferramentas e testes) continuem no
     primeiro modo; a política entra só por `shader_environment.cpp`.
5. **`d8612a6`, ferramentas** em `tools/native-lowering-diff/` (`modes.sh`, `hash.cpp`, `cfg_cmp.cpp`, `tables.h`), com
   linha em `tools/README.md` e em `AGENTS.md` 6. O `cfg_cmp` não usa mais `const_cast` sobre objeto `const` (S15-D7):
   os dois grafos são variáveis, fechadas e comparadas.

**Testes do segundo modo** (`native_shader.cpp`):
- **T1** `Native barrier no-op mode never takes a program the token mode accepts`: o programa de B2a, com e sem guarda,
  com a política ligada, continua no modo de tokens, com as mesmas palavras e os tokens do Maxwell.
- **T2** `… lowers a break with another inner scope open` (forma D de S15.11, três escopos):
  - o primeiro modo recusa com "native barrier cancellation mode" no `BREAK`; sem a política, continua recusado;
  - com ela, aceita sem `SSY`/`PBK`/`SYNC`/`BRK`, com 7 instruções descartadas e a recusa guardada;
  - no CFG traduzido, as lanes de `P0` pulam o trabalho e as outras o fazem.
- **T3/T4** `… is not opened by other refusals and still refuses a malformed program`:
  - "native unclosed reconvergence scope", "native reconvergence token", "native nested reconvergence token" e opcode
    não suportado ficam no primeiro modo, com a mesma mensagem;
  - `BSYNC` fora de ordem, `BREAK` de token fechado e `BMOV` (leitura de registrador de barreira) recusam no segundo
    modo.
- **Os 9 casos de S15.16 que mudariam:** cada `REQUIRE_FALSE(LowerToMaxwell(x))` virou `RequireTokenRefusal(x)`, 20
  pontos mais o laço de B2a. A função confere três coisas:
  - a recusa do primeiro modo;
  - com a política, que as duas recusas de barreira abrem o segundo modo com a recusa guardada;
  - que as outras recusas continuam como estão.

**S15-D9 (líder sozinho no atômico, `SHFL` depois do join): sem cobertura na nuvem.** `ExecuteNativeWarp` roda um bloco
só, com uma máscara de lanes fixa. Não modela fluxo de controle entre blocos nem a reconvergência das lanes depois do
join, que é justamente o comportamento do SPIR-V em dúvida. Um caso que encadeasse os blocos com máscaras escolhidas à
mão assumiria a resposta. O que fica sem cobertura: a reconvergência no merge estruturado das 3 agregações por compute
que atravessam um escopo (S15.16, pergunta 3). Só a rodada decide (luzes, sombras, deslocamentos de atômico). O "Pare
se" de S15.22 fala de o caso **falhar**; ele não existe, e a decisão de deixar `on` como padrão assim fica com o
planejador.

**S15-D8, cache quente de `on` para `off` (verificado por leitura).** O único lugar que chama o `LowerToMaxwell` é o
`GenericEnvironment::LowerNativeCode`. O `FileEnvironment` lê do disco o código já baixado e não baixa de novo. Logo, um
programa baixado em `on` continua rodando sem tokens depois de trocar para `off`, enquanto o cache existir. Está no
`env-switches.md` e precisa estar no roteiro do Windows: tirar o cache do lugar ao trocar o modo.

**Verificação:**
- `[native-shader]` caso a caso, mesmos objetos, base `a34ce4a` contra `d8612a6`:
  - os 408 casos da base dão o mesmo código de saída (403 passam; os 5 que quebram por chegar a código não ligado no
    harness quebram igual);
  - os 5 novos passam: 31, 20, 16, 12 e 6 asserções.
- Mutações, por caso derrubado:
  - commit 1: tirar a largura 2; aceitar qualquer largura. 2 de 2.
  - commit 2: seletor cru (cai pela exceção do frontend); sempre a metade alta (por asserção). 2 de 2.
  - commit 4, 8 de 8 (controle 0 de 5): tentar de novo em qualquer recusa; segundo modo primeiro; `SYNC` emitido no
    segundo modo; sem pareamento; `BREAK` de qualquer token; recusa não guardada; política ignorada; sem contagem.
  - comparador, com o header final: `BSYNC` que pula uma instrução muda as arestas nos 488; `WARPSYNC` como `NOP` muda
    as palavras nos 4 que o têm; controle 0.
- `policy-harness`: `run.sh`, 47 casos / 435 asserções nos builds e os processos isolados; `mutants.sh`, 54 de 54
  derrubadas (5 novas), base 0 de 49.
- `modes.sh` sobre o zip, com a ferramenta corrigida:
  - 1.002 lowerings aceitos na base iguais no `d8612a6`; 52 recusados passam a aceitos; 12 continuam recusados (os 6
    `ISBERD`, com e sem `geometry`);
  - 488 programas com o mesmo grafo e as mesmas palavras nos dois modos;
  - as mesmas contagens do protótipo, agora da ferramenta corrigida (S15-D6: é observação do corpus, não prova).
- `msvc-check` (base `a34ce4a`): 5 de 5 verificados, 0 achados.

**Não rodou:** SPIR-V e jogo; o caso de S15-D9 (acima).

**Windows** (`Release`, cache de shaders **fora do lugar** em cada troca de modo):
- **Ocarina, cabana e campo, `on`:**
  - luzes e sombras;
  - as duas chaves de compute de S13.49 fora das recusas;
  - as linhas `lowered in the barrier no-op mode`.
- **Ocarina, uma partida com `EDEN_POLICY=barrier_noop_fallback=off`** (cache fora do lugar), para o A/B de imagem.
- **Bananza até a caverna, `on`:** imagem igual e nenhuma linha do segundo modo além das esperadas.

```text
Item: S15 B2b. Commits: `6f12e66..d8612a6` (5 commits). Relato: `native-shader-gaps.md` S15.24.
Harnesses: [native-shader] caso a caso 408 iguais à base + 5 novos; policy-harness 47 casos / 435 asserções; modes.sh 1.002 iguais, 488 mesmo grafo.
Mutações: LDC 2/2, I2F 2/2, segundo modo 8/8 (controle 0), política 5/5 novas (54/54 no total), comparador 2/2 (controle 0).
msvc-check: 5 file(s): 5 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: shader_environment.cpp (no msvc-check).
Só o Windows confirma: luzes e sombras do Ocarina com on e off; recusas de compute; Bananza sem regressão.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (tradução; uma segunda tentativa de lowering só nos programas recusados por barreira).
Lacunas locais decididas: LowerToMaxwell com barrier_noop_fallback falso por padrão; RequireTokenRefusal nos 9 casos; sem caso de S15-D9 (executor de um bloco).
Parei por: fim da entrega.
```

### S15.25 Decisões sobre S15.23 (B3 parado) e S15.24 (B2b entregue) (planejador, 2026-11-12; sobre `e9011bf`)

**B3: a lista fechada ganha o resultado da amostra de profundidade; o codador segue com os commits 2 e 3 de S15.21.**
- *O que o commit 1 mostrou (relato S15.23, medido pelo codador):* com as tabelas de `BRX` servidas como em execução,
  os recusados por `Phi` são os mesmos 11; em 8 deles o braço não excluído é o resultado de um
  `BindlessImageSampleDrefImplicitLod` (o registrador do handle recebe, noutro caminho, o resultado de uma amostra),
  em 3 é `FPFma32`. A parada foi correta.
- *Decisão:* a lista de S15.21 passa a ser `FPAdd32`, `FPMul32`, `FPFma32` **e `BindlessImageSampleDrefImplicitLod`**
  (o opcode visto, como o rastreador o enxerga; se no ponto da decisão a instrução já tiver outro nome, o codador usa
  o equivalente e diz qual). Outras amostras e outros produtores continuam recusando até haver amostra.
- *Por que cabe na mesma mitigação:* o argumento de S15.21 nunca foi o tipo, é o efeito declarado: se a aresta
  executar, amostra-se `H` no lugar do que os bits do braço designariam. Um resultado de comparação de profundidade
  (0.0 a 1.0) usado como handle seria TIC 0 com TSC 0 a 1016: não é o que um programa faz de propósito, e o laço do
  filtro que reaproveita o registrador é a leitura mais simples (*hipótese*). Os forks resolvem estes mesmos programas
  pegando o primeiro braço definido. Continua atrás de `texture_handle_float_arm`, com o contador.
- *Acréscimo aos testes de S15.21:* **T1d**, o CFG de T1 com o braço produzido por uma amostra `Dref`: resolve para
  `H` com `accept`, recusa com `refuse`; em T2 entra uma amostra **sem** comparação de profundidade como braço
  (continua recusada). Mutação: aceitar qualquer amostra.
- *Revisão:* a extensão da lista é escopo que o parecer S15.19 não viu; fica marcada aqui para a revisão do diff
  conferir (o revisor pode bloquear lá). Não abre rodada de desenho: é a mesma heurística, com um produtor a mais e a
  evidência do dump.

**Alvos de `BRX` da captura: defeito confirmado** (S15.23, medido nas 294 tabelas do dump: o `.txt` e a captura tiram
a base e erram por `cabeçalho / 16`; o CFG em execução está certo). Vira pedido ao codador, localizado, depois do B3:
`program_capture.h`, `ResolveCaptureIndirectBranches`, alvos como o runtime os calcula, com teste que falha sem a
correção e a lista do que consome esses alvos (extensão da captura além do primeiro `EXIT`, frontend direto, `.txt`).

**B2b: entregue (S15.24), vai ao revisor; o padrão `on` fica.**
- O caso de S15-D9 (líder sozinho no atômico, `SHFL` depois do join) **não tem cobertura na nuvem**: o executor de
  warp roda um bloco só. O "pare" de S15.22 falava de o caso falhar; ele não existe. *Decisão:* `on` continua padrão
  no `dev` (4.1: é o que faz os computes rodarem; `off` selecionável), com a lacuna dita; **o que decide é a rodada do
  Ocarina** (luzes, sombras, comparação com `off`) e o Bananza sem mudança. Antes do `main`: a imagem conferida e, se
  possível, o caso de S15-D9 num executor que rode mais de um bloco (fica em `handoff-planner.md` 6).
- S15-D8 confirmado pelo codador: um programa baixado em `on` continua valendo com `off` enquanto o cache existir.
  O roteiro do Windows manda tirar o cache a cada troca.


### S15.28 Parecer do diff do B2b sobre `5d77834` (revisor, 2026-11-12)

**Veredito: aprovado como mitigação declarada. [B] abertos: nenhum.** Peça: `d852da7`, `b3166a9`, `dcc1ef5`,
`92dff5e`, `d8612a6`, contra S15.22 (S15.16/S15.18 e S15-D6 a D9), relato S15.24 e decisão S15.25.
S15.26 e S15.27 estão reservadas aos relatos dos pedidos da caixa do codador; este parecer não revisa B3 nem os alvos
capturados de BRX. Nenhuma mudança de código feita pelo revisor.

**Fidelidade ao fechamento (verificado por leitura):**
- `lower_to_maxwell.h`, `LowerToMaxwell`: a tentativa Tokens roda primeiro, inclusive as repetições por reserva de
  uniformes. Sucesso retorna imediatamente, antes da tentativa NoOp; `off` também retorna o primeiro resultado.
  Só as mensagens exatas `native barrier cancellation exit path` e `native barrier cancellation mode` permitem
  retry. O NoOp guarda motivo/offset do primeiro modo inclusive quando também recusa. Cada modo começa sua própria
  reserva em 216. Não há fallback genérico para opcode, token ou outra recusa.
- `LowerToMaxwellPass`: o NoOp retira BSSY/BSYNC/BREAK da emissão, mantém abertura única/ordem dos tokens e exige
  token aberto no BREAK; WARPSYNC cheio emite MEMBAR. Não mexe na via Tokens fora das correções LDC/I2F e do
  parâmetro novo. EXIT dentro de escopo e os caminhos CALL/RET sem pilha Maxwell seguem a escolha explícita de
  S15.16, não uma prova de reconvergência. Os offsets de origem continuam sendo marcados antes da instrução,
  inclusive para as instruções sem emissão, e a relocação usa esse mapa.
- LDC largura 2 chega a `Size::U16` de `load_constant.cpp`, que usa GetCbuf de 16 bits sem sinal; larguras 1/3
  continuam recusadas. No I2F, apenas size 1 multiplica a metade por dois; os seletores de byte e de palavra não
  mudam. `integer_floating_point_conversion.cpp` exige 0/2 para U16 e extrai a partir de selector × 8.
  Os testes de valor distinguem largura, metade e sinal; a recusa das larguras sem amostra continua exercitada.
- `policy_registry.h`: sexta entrada, fronteira de processo, on experimental por padrão e off compat, sem alias;
  projeção tipada e nota da mitigação entram no Describe. `GenericEnvironment::LowerNativeCode` é o chamador de
  produção e passa a política; as outras chamadas do lowering conservam o argumento padrão falso. A linha por
  programa e as exceções trazem o modo e a recusa que o abriu; a contagem inclui barreiras retiradas e WARPSYNC
  convertido, como o texto do log declara. É uma escolha na L4 consumida no lowering existente, sem seleção por jogo.
- Os testes T1/T2/T3/T4 distinguem preservação dos tokens/palavras, entrada no NoOp, fluxo por predicado, motivos
  de recusa preservados e erro posterior no NoOp. `RequireTokenRefusal` não transforma automaticamente toda recusa
  antiga em aceitação: nas duas classes confere a entrada/metadados do retry, nas outras confere o primeiro modo;
  a aceitação da forma D é exigida separadamente. O caso de fluxo visita os blocos para P0 verdadeiro/falso;
  não é teste de reconvergência de um warp.

**Deixas do desenho e limites:**
- **S15-D6 mantida:** os 488 grafos fecham arestas através de instruções predicadas e tornam as barreiras transparentes;
  `cfg_cmp` não conserva equivalência das máscaras ativas. As 1.002 emissões iguais são observação relatada do corpus;
  a garantia estrutural de não retentar aceitos vem do seletor acima. Não provam correção dos programas novos.
- **S15-D7 incorporada (verificado):** `ga`/`gb` são variáveis, sem o const_cast sobre objeto const. `hash.cpp`,
  `cfg_cmp.cpp`, `tables.h` e `modes.sh` estão integrados e documentados como investigação, não harness. Os totais e
  controles/mutações da ferramenta corrigida foram refeitos em S15.24; não reutilizei como prova a execução do protótipo.
- **S15-D8 incorporada (verificado por leitura):** `FileEnvironment::Deserialize` restaura o código baixado;
  `ReadInstruction` usa esse código. A identidade/salt não inclui a política. Assim, **on → off com cache quente não
  restabelece a recusa** dos programas NoOp armazenados. `env-switches.md`, S15.24 e o roteiro exigem retirar o cache
  a cada troca. A conferência desta revisão é estática, não uma partida com cache quente. Off continua selecionável
  sob esse protocolo explícito, aceito no fechamento; não anunciar recusa efetiva só pela linha da política.
- **S15-D9 permanece sem cobertura, sem [B] novo.** O desenho já aceita o relaxamento como mitigação e manda declarar
  a lacuna se o executor não modelar a forma; S15.25 mantém on explicitamente com essa lacuna. Sem evidência de
  resultado errado, não converto a hipótese em bloqueante nem exijo executor novo para este diff. MEMBAR continua
  sem ser espera de lanes; o caso por bloco não resolve o risco das agregações. Antes do main, cumprir a rodada de
  imagem do Ocarina on/off, cabana/campo e luzes/sombras, e Bananza até a caverna sem regressão; o caso específico
  com líder/atômico/SHFL continua aberto com o planejador. Se aparecer deslocamento/valor errado atribuível ao NoOp,
  a consequência é [B], e a validação de um caso mínimo dessa ocorrência pode ser feita sem construir um executor geral.
- **[D] S15-D10 — custo de programas novos não é só a segunda tradução (verificado; tamanho do efeito é hipótese).**
  Não há instrumentação nova por draw/report/dispatch, mas os programas que antes recusavam passam a executar e podem
  acrescentar trabalho de GPU, efeitos de atômico e criação de pipelines. A estimativa de custo apenas de tradução
  em S15.24 não limita isso. Alternativa: aproveitar o A/B on/off de imagem do Ocarina com cache retirado, comparando
  trecho e draws por quadro e registrando tempo de quadro/cauda segundo `perf-ledger.md` 0; separar compilação a frio
  da execução. Medida acima do orçamento é [B] pela regra geral; não há medida nesta revisão.
- **Fora do diff:** nada crítico novo; os consumidores Maxwell e o cache foram lidos para conferir o diff.

**Rodou:** só leitura do diff completo, desenho/decisão, chamadores, cache e testes; `git diff --check` com
`core.whitespace=cr-at-eol`, limpo. **Não rodou:** nenhuma repetição dos resultados conferíveis de S15.24 e da linha
`d852da7..d8612a6` no validation-log: 408 casos com o mesmo status da base (403 passam, 5 atingem código não ligado),
5 novos passam (31/20/16/12/6 asserções relatadas); mutações LDC 2/2, I2F 2/2, NoOp 8/8, comparador 2/2,
controles zero; política 47 casos / 435 asserções e 54/54 mutações, base 0/49; corpus 1.002 iguais e 488 grafos iguais;
msvc-check 5/5, zero achados. O mutante I2F de seletor cru cai por exceção do frontend, como o relato distingue.
Sem suspeita que justificasse repetir suítes; sem build/link SPIR-V, MSVC, GPU, jogo ou A/B novo.
`shader_environment.cpp` só analisado pelo msvc-check do codador, sem compilação real na nuvem. O aprovado é o diff
como mitigação no dev; imagem, custo e o protocolo de cache continuam devidos no Windows antes do main.
### S15.26 Relato: B3, commits 2 e 3, política `texture_handle_float_arm` e a heurística com a lista estendida (codador, 2026-11-12; `5d77834..11b961f`)

O commit 1 é `185ba38` (S15.23).

**Commit 2, `c0ddffb`: política L4 `texture_handle_float_arm`.**
- Modos `accept` (padrão, `experimental`, com a nota da mitigação) e `refuse` (`compat`, a recusa de antes). Sem apelido.
- `env-switches.md` diz o efeito, o contador e que o cache de shaders em disco tem de sair do lugar ao trocar o modo.
- Testes: caso `policy texture_handle_float_arm: …`; as cadeias das linhas efetivas passam a terminar na sétima política.

**Commit 3, `11b961f`: a heurística.**
- **Rastreador** (`buffer_texture.h`):
  - `FindForUse` guarda, para cada aresta inválida, o valor do braço já sem os `BitCast` (`invalid_arms`).
  - A prova roda primeiro, como antes. Uma aresta que ela não exclui só passa se o rastreador foi criado com
    `accept_unproven_arms` **e** se `AcceptedUnprovenArm` reconhece o produtor.
  - A lista fechada é `FPAdd32`, `FPMul32`, `FPFma32` e `BindlessImageSampleDrefImplicitLod`. O opcode é o que o
    rastreador vê nesse ponto; o `TexturePass` só troca as amostras depois.
  - O uso resolve para `H`, e `FormCounts::float_arms_accepted` conta uma vez por uso.
- **Política:** chega por `HostTranslateInfo::accept_float_handle_arm`.
  - Padrão falso: os testes, as ferramentas e o OpenGL continuam com a recusa.
  - `vk_pipeline_cache.cpp` lê a L4 (`Core::Policy::Session().texture_handle_float_arm_accept`).
  - `TexturePass` cria o rastreador com a política.
- **Rastro:** `float arms accepted without an exclusion proof N (policy texture_handle_float_arm)` na linha
  `[BufferTexture]` e no texto da recusa `Unresolved buffer-backed texture expression`.
- `NATIVE_TRANSLATOR_SALT` sobe para `0x4f554e4345a00007`.
- A sonda ganhou `FLOAT_ARM=accept`.

**Testes** (`native_shader.cpp`). Um construtor, `UnprovenArmProgram`: o CFG do caso "Texture Phi specialization", com
o segundo desvio dependendo de `R3`, de modo que a prova não exclui a aresta `clobber → merge`.
- **T1, T1c e T1d** `Texture handle Phi with an unproven arithmetic or depth-sample arm resolves only under the policy`:
  - braços `FPAdd`, `FPAdd(1.0, 0.0)` (bits `0x3f800000`, handle válido; o comentário diz que o console amostraria esse
    handle), `FPMul`, `FPFma` e a amostra `Dref`;
  - sem a política, todos recusados, com contador 0 (é o que mostra que a prova falha);
  - com ela, todos resolvem para a tabela de `H` (`cb0+0x510`), com contador 1.
- **T2** `… keeps refusing every other unproven arm under the policy`, todos recusados com a política:
  - `LoadStorage32`, palavra de cbuf, constante, inteiro atrás de dois casts, `UndefU32`, a tabela `cb0+0x520`;
  - a amostra **sem** comparação, pelo componente extraído: o produtor fica `CompositeExtractF32x4`;
  - `FPNeg32` e `FPMax32`.
- **Fiação:** `Texture pass takes the unproven-arm choice from the host` (`TexturePass` com
  `accept_float_handle_arm` falso recusa; verdadeiro resolve).

**T3 (medido, a sonda sobre o dump de 2026-11-10, com `CBUF_WORDS=0:1320=98368 DEVICE_LIMIT=1048576`):**
- `refuse`: 1.104 aceitos e 11 recusados por `Phi`.
- `accept`: 1.115 aceitos e nenhum `Phi`.
- Os 7 recusados no lowering são iguais nos dois (a sonda baixa sem o segundo modo de B2b).
- Sem a palavra de tamanho, os 11 passam a parar na contagem da tabela, como os outros 102.

**Verificação:**
- `[native-shader]` caso a caso, cada árvore com os próprios objetos do `ir_suite`, base `5d77834` contra `11b961f`:
  os 413 casos da base dão o mesmo código de saída (408 passam; os 5 que quebram na base quebram igual); os 3 novos passam
  (49 asserções). `[buffer-texture-forms]`: 36 casos / 51.013 asserções (base: 33 / 50.964).
- Mutações do commit 3, 7 de 7 (controle 0 de 4):
  - aceitar qualquer braço não excluído;
  - aceitar qualquer produtor `F32`;
  - decidir pelo tipo antes de tirar os casts (o braço guardado com os casts, aceito pelo tipo sob um cast);
  - não contar;
  - ignorar a política no `TexturePass`;
  - tirar a amostra `Dref` da lista;
  - aceitar qualquer amostra (a de cor, pelo componente).
- `policy-harness`: `run.sh`, 48 casos / 468 asserções nos builds e os processos isolados; `mutants.sh`, 59 de 59 (5
  novas), base 0 de 50.
- `msvc-check` (base `5d77834`): 8 de 8 verificados, 0 achados.

**Não rodou:** SPIR-V e jogo.

**Windows:**
- **Ocarina, cabana, cache de shaders fora do lugar:**
  - **sombras**;
  - nenhuma recusa da classe `Unresolved buffer-backed texture expression Phi`;
  - o contador maior que zero na linha `[BufferTexture]`.
- **Ocarina com `EDEN_POLICY=texture_handle_float_arm=refuse`** (cache fora do lugar), para o A/B de imagem.
- **FE e Bananza abrindo,** com o contador em zero.

```text
Item: S15 B3. Commits: `5d77834..11b961f` (2 commits; o commit 1 é `185ba38`). Relato: `native-shader-gaps.md` S15.26.
Harnesses: [native-shader] caso a caso 413 iguais à base + 3 novos; [buffer-texture-forms] 36 casos / 51.013 asserções; policy-harness 48 casos / 468 asserções; sonda T3 1.104 → 1.115.
Mutações: heurística 7/7 (controle 0), política 5/5 novas (59/59).
msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_pipeline_cache.cpp (no msvc-check).
Só o Windows confirma: sombras do Ocarina com accept e refuse; contador em zero no FE e no Bananza.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (tradução; um vetor de braços por FindForUse que chega à prova).
Lacunas locais decididas: política por HostTranslateInfo (falso por padrão fora do Vulkan); amostra sem comparação testada pelo componente extraído; contador uma vez por uso.
Parei por: fim da entrega.
```

### S15.27 Relato: alvos de `BRX` da captura como o runtime os calcula (codador, 2026-11-12; `e9b815f..5be8dd5`)

**Commit `5be8dd5`** (`program_capture.h`, `ResolveCaptureIndirectBranches`).
- O índice do alvo passa a ser `valor / 16`, qualquer que seja o cabeçalho. O valor da tabela é o deslocamento em bytes a
  partir da instrução 0, a base relativa do `BRX` (o `LowerToMaxwell` confere que ela é 0); é esse o endereço que o
  programa traduzido usa (`NativeProgramAddress`).
- A regra antiga tirava `header_size` quando todo valor passava dele. Saiu.
- `CaptureIndirectResult::base` fica sempre 0. O `header_size` continua no parâmetro, para não mexer nos chamadores.

**Teste** `Native capture takes BRX targets as the run-time does, whatever the header` (`native_shader.cpp`):
- um `IMNMX`/`SHF`/`LDC`/`BRX` reconhecido pelo rastreador da captura, o primeiro `EXIT` na instrução 4 e o bloco de
  cauda (9 e 10) que a tabela seleciona (valores `0x90` e `0xa0`, os dois acima de `0x80`);
- com cabeçalho `0x80` e com 0: a captura estende até 11 instruções e os alvos são `{9, 10}`;
- com a regra antiga (o `program_capture.h` de antes posto de volta), o caso cai por asserção: a captura fica em 5
  instruções e os alvos seriam 1 e 2.

**A captura não muda (medido; driver avulso que refaz `ProgramCaptureState` e `ResolveCaptureIndirectBranches` sobre cada
`brx_stage*.bin` dos dois dumps do repositório, usando o próprio `.bin` como memória do jogo e o `.txt` como tabelas):**
- O driver reproduz o dump: com o código de antes, os 728 arquivos saem com o tamanho do `.bin` gravado.
- Com a correção, **nenhum programa muda de tamanho nem de hash do código capturado** (474 programas distintos). A
  condição de parada do pedido, "a correção mudar o código capturado", não ocorreu.
- **Os alvos mudam:** nas 560 tabelas, os alvos novos são `palavra/16`, e nenhum fica fora da captura. Mudaram as 551
  tabelas dos 465 programas com cabeçalho `0x80`; as 9 dos computes (cabeçalho 0) ficaram iguais.

**Quem consome esses alvos e o que muda em cada um:**

| Consumidor | Onde | O que muda |
| --- | --- | --- |
| A extensão da captura além do primeiro `EXIT` | `ResolveCaptureIndirectBranches`, o `furthest` | o alvo mais distante agora é o certo. Nos dois dumps a extensão não mudou, mas um programa cujo bloco de cauda ficava até 8 instruções além do último alvo antigo passa a ser capturado inteiro, em vez de parar antes e lançar "Invalid native indirect branch address" na tradução |
| O frontend direto | `shader_environment.cpp`, `native_indirect_tables` → `NativeIndirectTargetsAt` → `AnalyzeFlow` (`frontend/ampere/translate.cpp`, `flow.cpp`) e a chave `VerdictKey` em memória | os blocos de destino dos `BRX` passam a ser os certos. Só com `EDEN_NATIVE_FRONTEND=ampere/auto/compare`; o padrão (`lower`) não usa esses alvos |
| O cache de shaders em disco | `shader_environment.cpp`, gravação e leitura de `native_indirect_tables` (`FileEnvironment`) | um cache gravado antes guarda os alvos antigos, que só o frontend direto lê. O `NATIVE_TRANSLATOR_SALT` **não** subiu: o código baixado e a identidade não mudam no caminho padrão. Fica para o planejador decidir se sobe por causa do frontend direto |
| O dump | `shader_environment.cpp`, o `.txt` de `brx_stage` | mesmo formato; `base` passa a ser `0x0` e os alvos são `palavra/16` |
| O log | `native BRX at instruction …` | `base 0x0` |

**Verificação:**
- `[native-shader]` caso a caso com a correção: 413 casos com o mesmo código de saída da rodada anterior (412 passam e
  5 quebram como na base; contando os novos do B3) e os 4 novos passam.
- `msvc-check` (base `312cb25`): 2 de 2, 0 achados.

**Não rodou:** jogo; o frontend direto (fora do padrão).

```text
Item: alvos de BRX da captura. Commits: `e9b815f..5be8dd5` (1 commit). Relato: `native-shader-gaps.md` S15.27.
Harnesses: [native-shader] caso a caso 413 iguais + novos; driver de captura sobre os dois dumps: 474 programas com o mesmo código capturado, 560 tabelas com alvos palavra/16.
Mutações: a regra antiga derruba o caso novo por asserção.
msvc-check: 2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: nenhum.
Só o Windows confirma: nada no caminho padrão (o código capturado dos dumps não muda); com EDEN_NATIVE_FRONTEND, os alvos novos.
Custo esperado: nenhum.
Lacunas locais decididas: header_size mantido no parâmetro; base sempre 0; sal não sobe (decisão ao planejador).
Parei por: fim da entrega.
```


### S15.29 Decisões sobre as entregas S15.26 (B3) e S15.27 (alvos de `BRX`) (planejador, 2026-11-12; sobre `93754ae`)

- **B3 entregue** (S15.26): com `accept`, a sonda passa de 1.104 para 1.115 aceitos no dump de 2026-11-10 e nenhum
  `Phi` sobra (relato do codador). Vai ao revisor com a extensão da lista marcada como escopo novo. Padrão `accept` no
  `dev` (4.1), A/B de imagem pelas políticas na rodada.
- **Alvos de `BRX` da captura** (S15.27): corrigidos como o runtime os calcula; nenhum programa do dump muda de
  tamanho nem de hash. **O sal não sobe** (decisão): o caminho padrão não lê esses alvos; um cache em disco gravado
  antes guarda os alvos antigos, que só o frontend direto (`EDEN_NATIVE_FRONTEND`, experimental) leria. Quem for usar
  esse frontend tira o cache do lugar. O que derrubaria: o frontend direto virar padrão sem essa limpeza.
- **Rodada:** uma só para B2b, B3, D4 e D5, roteiro em `handoff-planner.md` 3; perfis `nobarrier`, `nophi` e
  `noshader` no arquivo de exemplo, para o A/B de imagem.


### S15.30 Parecer do diff do B3 sobre `8580e7` (revisor, 2026-11-12)

**Veredito: aprovado como mitigação declarada. S15-B2 atendido no diff; [B] abertos nesta peça: nenhum.**
Peça: `185ba38`, `c0ddffb`, `11b961f`; pedido S15.21/S15.25, relatos S15.23/S15.26. Inclui a extensão da lista a
`BindlessImageSampleDrefImplicitLod`, que S15.19 não havia revisado. Não aprova imagem nem promoção ao main.

**Verificado por leitura:** `buffer_texture.h`, `FindForUse` tenta Find/prova antes da heurística, guarda o braço
correspondente a cada aresta inválida depois de remover casts, e só aceita uma aresta não excluída com a opção do
host e um dos quatro produtores da lista. Origens incompatíveis, donos diferentes, ciclos, limites de coleta e
produtores restantes continuam recusando pelos caminhos anteriores. `Find`/`FindRaw` não ganham a heurística.
A contagem sobe uma vez por uso resolvido, só depois de Materialize ter sucesso; não mede número de arestas nem uso
em execução do shader. A substituição continua resolvendo para a origem H, inclusive se o braço seria handle válido.

A amostra Dref adicional não ganha uma justificativa por tipo: é a mesma aproximação declarada de S15.25, sustentada
pelo relato do corpus (8 dos 11 programas), selecionável e contada. T1c fixa a escolha para FPAdd(1,0), bits
0x3f800000, numa aresta que o teste deixa alcançável; T1d cobre a amostra Dref, e T2 mantém recusada a amostra de cor
por seu componente extraído. O teste confere recusa sem política antes de exigir resolução com ela.
`TexturePass` monta toda a lista antes de trocar os opcodes das amostras, portanto o produtor Dref ainda tem o nome
que o predicado reconhece quando FindForUse o consulta. O teste de fiação chega ao TexturePass real.

**Política/cache (verificado):** sétima entrada L4, accept experimental por padrão, refuse compat, sem alias;
Vulkan passa a escolha por `HostTranslateInfo`, cujo padrão falso mantém ferramentas/testes/OpenGL na recusa.
O sal nativo sobe de 6 para 7; a troca accept/refuse ainda pede retirar o cache, explicitado no doc da chave.
A política atua na tradução comum, sem nome/ID de jogo. O risco residual de amostrar H se o outro braço executar
está declarado; a evidência de S15.23/26 não prova exclusão nem correção visual. Não achei obrigação de 4.1 ausente.
A sonda nova baixa os BRX, instala as palavras nos endereços que o rastreador Maxwell encontra e usa o mapa de
endereços do lowering; não usa os alvos antigos do txt como destinos de execução. Não tratei o corpus como teste GPU.

- **[D] S15-D10 também se aplica ao B3:** aceitar shaders antes recusados acrescenta trabalho executado;
  “só tradução” não limita custo no jogo. Usar o A/B accept/refuse já previsto, com cache retirado e janela comparável,
  para imagem e custo. Não é [B] sem medida acima do orçamento ou evidência de resultado incorreto.
- **Fora do diff:** nenhum defeito crítico novo. A ferramenta de arquivo do corpus tem parecer separado
  `dumps/README.md` Dump.1; o achado não demonstra alteração do corpus usado no relato do B3 e não bloqueia esta peça.

**Rodou:** só leitura e diff check com CRLF permitido, limpo. **Não rodou:** sem repetir as execuções conferíveis de
S15.23/26 e validation-log: 413 casos da base com o mesmo status + 3 novos (49 asserções), formas 36 casos / 51.013
asserções; heurística 7/7 mutações, controle 0/4; política 48 casos / 468 asserções, 59/59 mutações, base 0/50;
sonda 1.104 → 1.115 aceitos, 7 recusas de lowering iguais, msvc-check 8/8 sem achados. Sem link SPIR-V, build MSVC,
GPU, jogo ou A/B; vk_pipeline_cache.cpp só no msvc-check relatado. Windows: sombras/recusas/contador do Ocarina e
contador zero no FE/Bananza; no Bananza comparar com o piso preto já conhecido, sem declarar que foi consertado.

### S15.31 Parecer do diff dos alvos de BRX sobre `8580e7` (revisor, 2026-11-12)

**Veredito: aprovado. [B] abertos: nenhum.** Peça `5be8dd5`, pedido S15.25, relato S15.27, decisão S15.29.

**Verificado por leitura:** `ResolveCaptureIndirectBranches` retira apenas a escolha da base por header; o índice
válido passa a ser valor/16, mantendo alinhamento, limite, extensão, rollback e deduplicação anteriores. Isso bate
com `NativeProgramAddress`, que indexa o mapa por address/16, e com o BRX de base relativa zero aceito pelo lowering.
O teste novo usa header 0x80 e zero com alvos depois do primeiro EXIT e exige extensão/índices corretos; a regra antiga
falha nesse caso conforme a mutação relatada. Os consumidores e o efeito na extensão estão listados em S15.27.
A decisão de não subir sal é S15.29; é aceitável no caminho padrão com a evidência limitada aos programas medidos,
não uma afirmação de que nenhuma captura futura muda. O código que decide a extensão agora pode alcançar cauda antes
omitida, que é o efeito pretendido e protegido pelo caso novo.

- **[D] S15-D11 — aritmética do relato não fecha (verificado).** S15.27 diz 413 casos, depois 412 passam + 5 quebram,
  e “4 novos”. Contagem estática das declarações com tag native-shader: `5d77834` tem 413, `11b961f` tem 416,
  `5be8dd5` tem 417. O diff de BRX adiciona um caso; os outros três são do B3. Isso é compatível com 412 verdes + 5
  falhas conhecidas no total final, mas não comprova esses status. Alternativa: corrigir o relato/registro pelos logs
  originais, separando 413 + 3 + 1 e preservando as cinco falhas conhecidas. Não repeti a suíte por erro de soma.
- **[D] S15-D12 — protocolo de cache do frontend direto falta no doc da chave (verificado).** S15.29 manda retirar
  cache antigo ao usar EDEN_NATIVE_FRONTEND; a linha em env-switches.md só enumera os modos. FileEnvironment restaura
  native_indirect_tables antigas sem mudança de sal neste commit. Alternativa: pôr o aviso na linha da chave antes
  de diagnosticar o frontend direto; o padrão lower não usa esses destinos e esta limitação não bloqueia a correção.
- **Fora do diff:** nenhum crítico novo. A correção não modifica a regra preexistente que descarta entradas zero.

**Rodou:** leitura, contagem estática por tag nos três commits e diff check, limpo. **Não rodou:** sem repetir driver
(728 arquivos/474 programas, código capturado inalterado; 551 de 560 tabelas mudam), mutação da regra antiga nem
msvc-check 2/2 já relatados. A soma defeituosa não foi tratada como execução independente de 417 casos.
Sem GPU, jogo ou execução do frontend direto. A/B de jogo não necessário só para essa fórmula; não há validação nova
na nuvem de uma sessão com cache antigo.

### S15.32 Decisão sobre os pareceres de 2026-11-12 (`d38d850`): B3 e alvos de `BRX` aprovados (planejador, 2026-11-12)

- **B3 aprovado como mitigação declarada** (S15-B2 atendido no diff; a extensão da lista de S15.25 passou). Falta o
  Windows: imagem com `accept` e com `refuse`. **S15-D10** (programas antes recusados passam a custar em execução):
  de acordo; a rodada mede o Ocarina com as duas mitigações ligadas contra `noshader`, e o que passar do orçamento é
  tratado como custo de item (`AGENTS.md` 4).
- **Alvos de `BRX` aprovados.** **S15-D11** (a contagem de casos do relato S15.27 não fecha): fica registrado; as
  contagens de S15.27 valem como relato com essa ressalva, e a próxima entrega do codador na área relata a contagem
  do `[native-shader]` de novo. **S15-D12: incorporada** (a linha de `EDEN_NATIVE_FRONTEND` em `env-switches.md` agora
  diz para tirar o cache antes de usar o frontend direto).


### S15.33 B5, `EXIT` dentro de escopo aberto (Bananza) no segundo modo do B2b: desenho curto (planejador, 2026-11-12; rascunho para revisão; sobre `1036299`)

**Problema (verificado).** O Bananza teve 22 recusas `native unclosed reconvergence scope` na partida `064330` de
`d89f3c5` (`docs/logs/2026-11-12-s13d-shaders-d89f3c5`), **todas do mesmo programa**, `0x29173bc200`, que está no zip
(`2026-11-11-jogos`, `040074a01bf12000_native_29173bc200_rejected_at_180.bin`). A forma é: `BSSY` (`0x945`) em `0x100`,
desvios condicionais, descarte de fragmento (`0x95b`) em `0x170`, `EXIT` incondicional em `0x180`, `BSYNC` (`0x941`) em
`0x190`. Quem recusa é `case 0x94d` de `LowerToMaxwellPass`: `if (!barrier_tokens.empty()) return fail(index, "native
unclosed reconvergence scope")`. É uma recusa do modelo de tokens, a mesma família das duas que já abrem o segundo modo
(S15.22).

**Por que entra agora.** S15.18, pergunta 2, deixou essa recusa fora do segundo modo **por falta de amostra**, com a regra
de entrar quando houvesse dump do Bananza e com os programas dele no comparador. A amostra existe e é a única recusa que o
Bananza tem no zip.

**Mecanismo.** Em `LowerToMaxwell`, a condição que abre o segundo modo passa a aceitar também `"native unclosed
reconvergence scope"`. Nada mais muda: o segundo modo já trata o `EXIT` dentro do escopo como saída por thread (tabela de
S15.16, `case 0x94d`), e o fim do programa continua decidido pelos desvios pendentes, pelos alvos de `CALL` e pelo `BRX`.
**Medido nesta sessão** (cópia local de `lower_to_maxwell.h` com só essa mudança, `drv.cpp` com `barrier_noop_fallback =
true`, todas as chegadas do zip): o programa do Bananza passa a `OK`; os 56 aceitos do Ocarina e os 2 do Kirby continuam
aceitos; os 7 `ISBERD` do Ocarina continuam recusados.

**O que não muda.** Programa que o primeiro modo aceita (nunca entra no segundo); as outras recusas de token ("native
reconvergence token", "native nested reconvergence token", "native barrier cancellation bounds", sincronização de warp)
continuam fora até ter amostra; a política (`barrier_noop_fallback`, padrão `on`) e o `off` que volta à recusa. **É a mesma
mitigação declarada** (reconvergência não provada); `env-switches.md` cita a terceira mensagem no mesmo commit.

**Testes.** (1) Caso com as palavras reais do programa do Bananza até o `BSYNC` e o `EXIT` final: `LowerToMaxwellPass` no
primeiro modo recusa com a mensagem; `LowerToMaxwell` com a política aceita, `barrier_noop_mode == true`,
`token_refusal` igual à mensagem; sem a política, recusa. (2) O T3 de S15.16 hoje afirma que essa mensagem **não** entra no
segundo modo: passa a afirmar o contrário para ela, e continua afirmando para as outras. (3) Mutações: tirar a mensagem da
condição (derruba 1); abrir o segundo modo para qualquer recusa (derruba o T3 nas outras mensagens). (4) Comparador
sobre o zip (`drv.cpp` com a política): o resultado acima.

**Medidas no Windows.** Bananza até a caverna, `base`: as 22 recusas somem e aparece a linha `lowered in the barrier
no-op mode` para `0x29173bc200`; imagem igual ou melhor (o chão preto conhecido continua sendo critério de "não piorar");
uma partida com `barrier_noop_fallback=off` só se a imagem mudar. Cache de shaders do Bananza fora do lugar.

**Classe:** localizada (estende o gatilho de uma mitigação aprovada; muda o caminho de um programa de um jogo de
referência). Uma revisão do desenho junto com o B4 e uma do diff.


### S15.35 Parecer do desenho B5 sobre `8208a0d` (revisor, 2026-11-12)

**Veredito: aprovado como extensão da mitigação declarada. [B] abertos: nenhum.** Peça S15.33; o fechamento do
planejador e a revisão do diff continuam devidos. Não é aceite do código de uma cópia local nem da imagem do Bananza.

**Verificado por leitura:** LowerToMaxwellPass recusa EXIT incondicional com barrier_tokens abertos. No modo NoOp,
BSSY/BSYNC usam a pilha de pareamento própria; a pilha Maxwell fica vazia e essa recusa não ocorre. O tratamento de
relocações/alvos pendentes, CALL e BRX já decide se a tradução continua depois do EXIT. Acrescentar só a terceira
mensagem ao seletor mantém o retorno imediato dos programas aceitos em Tokens e a recusa em off. O teste real
proposto e a adaptação do T3 distinguem essa extensão das outras recusas que continuam fora. Preservar a continuação
após o EXIT e o descarte real do fragmento faz parte de conferir o diff, não apenas obter bool de sucesso.

A justificativa é a amostra nova relatada do Bananza e a mesma aproximação do B2b, com política, log, contador e
protocolo de cache existentes; a nova mensagem tem de entrar também nos comentários/notas do registro L4, além do
texto de env-switches. A suposta impossibilidade de reconvergência errada não é assumida. O caso de um EXIT antes de
BSYNC continua sujeito ao relaxamento declarado; nenhuma observação do corpus prova semântica coletiva em geral.

- **[D] S15-D13 — custo/controle do A/B não depende de a imagem mudar.** Um fragmento antes recusado passa a executar;
  o efeito pode ser só custo ou escrita/oclusão sem diferença visível. Alternativa: levar on/off com cache retirado
  para a mesma rodada do Bananza e registrar imagem e custo comparáveis, em vez de condicionar o braço off à imagem.
  É o mesmo limite de S15-D10; não há custo medido nesta revisão que faça disso um bloqueante.
- **Fora do desenho:** nada crítico novo. A classificação localizada cabe ao delta do seletor sob a mitigação
  existente; não autoriza incluir outras recusas nem alterar o modo Tokens.

**Rodou:** só leitura do desenho e do lowering/chamadores, diff check. **Não rodou:** não repetidos driver/cópia local
nem a inspeção do zip já relatados (Bananza passa com a extensão; Ocarina 56 aceitos/7 ISBERD e Kirby 2 aceitos iguais).
Sem novo harness, mutação, IR, SPIR-V, jogo ou A/B. O teste real e o corpus serão conferidos no relato do codador.

### S15.34 B4, programas de task e mesh (`ISBERD`/`ISBEWR`): desenho de porte (planejador, 2026-11-12; rascunho para revisão; sobre `1036299`)

**Problema (verificado).** Depois de B2b e B3, o que o zip do Ocarina ainda recusa são **7 programas, todos `native
geometry ISBERD mode`** (tradutor do `dev` com a política do B2b ligada, nesta sessão). Na partida, isso dá dezenas de
milhares de recusas de pipeline gráfico (18.432 na partida de S13.49). **Esses programas são de mesh shading, não de
geometria:** o Switch 2 tem estágios task e mesh. O jogo liga o `MeshControl` (registrador `0x1150` em diante) e põe o
programa de task na posição do vértice e o de mesh na da tesselação (sem task, o de mesh fica na do vértice). Aqui não
existe nada disso: nem o registrador, nem os estágios (`grep` sem resultado em `src`). O programa é traduzido no estágio da posição em
que está (vértice ou tesselação) e o `ISBERD` cai em `case 0x923` de `LowerToMaxwellPass`, que só baixa a forma de
geometria (`!geometry || insn.Bits(75, 5) || insn.Bits(40, 24)` recusa).

**O que esses draws desenham: não se sabe.** É a primeira medida (abaixo, M0). O S15 pedia isso antes do desenho; o
usuário pediu para desenhar já. O desenho segue, e M0 decide a ordem de implementação contra o resto, não o desenho.

**Referência (lida nesta sessão, `Frizti/Fritchii` tag `fritchii-v5.8.4`, `4f5c531`; grau: leitura do código, sem
execução).**

| Peça | Onde no Fritchii | O que faz |
| --- | --- | --- |
| Registradores | `engines/maxwell_3d.h`: `MeshShaderA` `0x1150`, `MeshShaderB` `0x1154`, `MeshInitShader` `0x1158`, `IsMeshEnabled()` (bit 0 do `MeshControl`) | estado do mesh no 3D |
| Escolha do estágio | `shader_environment.cpp`, `mesh_slot`: com `IsMeshEnabled()` e programa nativo, a posição `VertexB` vira `Task` se a de tesselação estiver ligada, senão `Mesh`; a de tesselação vira `Mesh`. Com a posição de geometria ligada, lê um cabeçalho de primitiva do endereço guardado nela (`reserved[0..1]`) | estágio e os três registradores no ambiente |
| Chave do cache | `shader_cache.cpp`, `MeshStateHash`: os três registradores e o cabeçalho entram no hash dos programas de task e mesh | programa igual com estado de mesh diferente não colide |
| Lowering | `lower_to_maxwell.h`, `case 0x923`/`0x927` fora de geometria e tesselação: vira a pseudo-instrução `0xefc0` (livre no Maxwell), com destino ou dado, `Ra`, offset, `.32`, `.ATTR`, `.SKEW`, `.O`, escrita; recusa região que não seja 0 ou 3, leitura fora da região 3 e escrita sem `.O` | `ISBERD` (leitura) e `ISBEWR` (escrita) do buffer de estágio |
| Frontend Maxwell | `translate/impl/internal_stage_buffer_entry_read.cpp`: o `0xefc0` lido como acesso ao payload da task ou à saída do mesh, só nos estágios `Task`/`Mesh` | IR do acesso |
| Backend SPIR-V | `emit_spirv_mesh.cpp` (732 linhas), `emit_spirv_context.cpp`, `emit_spirv.cpp`, `emit_spirv_special.cpp` | `TaskEXT`/`MeshEXT`, payload, saídas por vértice e por primitiva, topologia |
| Pipeline | `vk_pipeline_cache.cpp`, `vk_graphics_pipeline.h` (`IsMeshPipeline`) | pipeline gráfico com estágios task/mesh, sem entrada de vértices |
| Draw | `vk_rasterizer.cpp`: o vertex count do draw é o número de grupos de task; `DrawMeshTasksEXT(groups, 1, 1)`; draw indireto de mesh é recusado com motivo | despacho |
| Dispositivo | `vulkan_device.h`: `VK_EXT_mesh_shader`, `taskShader` e `meshShader` | a 5060 Ti tem |

**Escopo deste porte (porte próprio, `AGENTS.md` 4: toca o caminho de draw, o cache de pipelines e o tradutor, que todos os
jogos usam).**

- **Entra:** as linhas da tabela acima, no caminho com `VK_EXT_mesh_shader`.
- **Fica fora, com o motivo:** a emulação por compute para placas sem a extensão (`mesh_fallback_limits.h`, arenas, sonda e
  levantamento; a placa do usuário tem a extensão; a recusa nessas placas é por motivo e com contador); o draw indireto de
  mesh (o Fritchii também recusa; recusa com motivo e contador aqui); `nx2_recipe` e `shader_warm` (arquivos de cache
  próprios do fork); `EDEN_NX2_NO_MESH` e `EDEN_NX2_NO_MESH_FILE` (diagnóstico do fork; se um desligamento for preciso
  para o A/B, entra como política L4 `mesh_draws=on/off`, não como `getenv`).
- **Contratos que o desenho fixa** (o codador para e reporta se a leitura contradisser um deles):
  1. **Só o programa nativo com `MeshControl` ligado muda de caminho.** Programa Maxwell, ou nativo com o bit desligado,
     tem o mesmo estágio, o mesmo hash e o mesmo pipeline de hoje (teste de hash igual para os dois casos).
  2. **A chave do pipeline e o hash dos programas incluem o estado de mesh** (os três registradores e o cabeçalho de
     primitiva quando lido). O formato do cache em disco muda de versão: o cache antigo é descartado com linha de log, não
     lido errado.
  3. **Sem a extensão, ou num draw indireto de mesh, o draw é recusado com motivo e contador** (como os draws sem
     pipeline hoje), nunca desenhado como vértice.
  4. **O draw de mesh não passa pelo caminho de vértices** (índices, buffers de vértice, instâncias): o rasterizador decide
     no começo do draw, pelo pipeline, e o resto do draw comum não vê o mesh. O que o draw comum faz antes da decisão
     (render targets, queries, binding de recursos) continua igual; o codador lista no relato o que pulou e por quê.
  5. **Thread:** tradução e criação de pipeline seguem as threads de hoje (a fila de tradução e os workers do cache); o
     estado de mesh é lido do 3D no mesmo ponto em que o ambiente lê o resto dos registradores. Nada de leitura do 3D
     fora desse ponto.
- **Ordem de commits** (cada um compila e tem um efeito): (1) registradores e `IsMeshEnabled`; (2) estágios `Task`/`Mesh`
  no `Shader::Stage` e nos `switch` que precisam deles, recusando em todo backend que não o SPIR-V; (3) lowering para o
  `0xefc0` e o frontend; (4) backend SPIR-V; (5) ambiente, hash e chave do cache; (6) pipeline e draw; (7) linha de log
  `[Mesh]` por partida: pipelines de mesh criados, draws de mesh por segundo, recusas por motivo.

**Testes.** Lowering: as palavras reais dos 7 programas do zip (`ISBERD` `ff0?7923 00000000 00007800`) viram o
`0xefc0` com os campos esperados, e cada forma recusada pelo Fritchii (região 1 e 2, leitura fora da região 3, escrita sem
`.O`) recusa aqui com a mensagem; o caso de geometria e o de tesselação de hoje continuam iguais. Frontend: `ir_suite.sh`
com o `0xefc0` num programa de mesh e num de task, contra o IR esperado. Backend: `spirv-val` do módulo de um programa de
mesh e de um de task do zip, se o `ir_suite` alcançar a emissão (senão, dito no relato). Hash: contrato 1. Mutações: uma por
contrato testável (estado de mesh fora do hash; estágio trocado; campo do `0xefc0` errado). Comparador: `drv.cpp` sobre o
zip com o estágio de mesh: os 7 passam; nenhum aceito muda.

**Medidas no Windows.**
- **M0 (antes da implementação, barata, na próxima rodada):** Fritchii na cabana e no campo do Ocarina, uma partida normal
  e uma com `EDEN_NX2_NO_MESH=1`, com uma captura de cada. A diferença é o que esses draws desenham. Se não aparecer nada
  visível, o B4 fica atrás da velocidade (`AGENTS.md` 1, item 3).
- **Depois:** Ocarina cabana e campo, `base`: as recusas de `ISBERD` somem; linha `[Mesh]` com pipelines e draws; imagem
  contra a captura do Fritchii; FPS contra a partida anterior (desenhar mais custa: dentro do orçamento, ou mitigação).
  FE, Bananza e Pokopia: linha `[Mesh]` com zero pipelines (o caminho não muda para eles) e nada pior.

**Aproveitar a obra (`AGENTS.md` 4):** nada de `perf-ledger.md` 6 ou 7 é desta área (draw de mesh e estágios novos);
não se aplica.

**Perguntas para a revisão.** (a) O cabeçalho de primitiva lido do endereço da posição de geometria (`reserved[0..1]`)
vem do Fritchii sem explicação; aceitar como suposição da referência, dita no relato, ou exigir uma segunda fonte (o
Eglantine também usa o `0xefc0`)? (b) A recusa nos backends GLSL e GLASM basta, ou eles precisam do estágio para compilar?
(c) Contrato 4: o que o draw comum faz antes da decisão (queries, render condicional) vale para um draw de mesh?


### S15.36 Parecer do desenho B4 sobre `8208a0d` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] abertos: S15-B3, S15-B4.** Peça S15.34, rodada única. A direção do porte nativo atende à
prioridade de imagem e usa os consumidores existentes de tradução/cache/draw; M0 pode ordenar a execução, como o
pedido autoriza. Os dois bloqueantes são contratos que precisam estar fechados antes do codador, não exigência de
reescrever o porte nem de implementar fallback compute.

**Referência conferida por leitura:** arquivos da tag Fritchii `fritchii-v5.8.4` citada (`4f5c531`), em particular
shader_environment, shader_cache, vk_pipeline_cache, vk_graphics_pipeline, vk_rasterizer, vulkan_device,
emit_spirv_mesh, emit_spirv e structured_control_flow. Não compilei nem executei o fork. O que ele faz é referência,
não prova de correção do nosso caminho.

- **[B] S15-B3 — falta o contrato de convergência do epílogo coletivo.** Na referência,
  `emit_spirv_mesh.cpp`, MeshEpilogue começa com OpControlBarrier de workgroup e publica os outputs; TaskEpilogue
  também precisa da conclusão coletiva. O próprio comentário aponta para `structured_control_flow.cpp`.
  Nesse arquivo, GotoPass recebe converge_exits para Task/Mesh; BuildTree faz **todos os EXIT saltarem para um único
  Return/epílogo**. O nosso BuildASL/GotoPass não tem essa opção e emite Return nos exits como antes. S15.34 lista
  lowering/frontend do acesso e backend, mas deixa fora esse mecanismo do estruturador e não fixa como as lanes
  que saem cedo alcançarão a barreira. Portar apenas a emissão prevista pode deixar invocações fora do epílogo
  coletivo; bool de lowering e módulo válido não provam essa propriedade de execução.
  **Fecha quando:** incluir a convergência de saídas Task/Mesh ou mecanismo equivalente no escopo/ordem, com condição
  restrita aos estágios novos e sem alterar os outros. Definir o epílogo coletivo também para task sem mesh emitido,
  e caso com saídas por ramos distintos que comprove um único ponto coletivo alcançado, mais mutação que reponha
  os returns separados. Não se exige executor geral novo: CFG/ASL e emissão do epílogo podem proteger o mecanismo;
  spirv-val e a rodada real continuam complementares.
- **[B] S15-B4 — estado no hash não fecha a atualização nem a identidade do snapshot.** `ShaderCache::RefreshStages`
  no nosso código retorna sem recalcular quando Dirty::Shaders está limpo; o hash da referência é calculado só
  depois dessa guarda. O cabeçalho novo é memória do jogo fora do código do shader. S15.34 exige incluir bytes no
  hash e ler estado ao construir o ambiente, mas não diz o que invalida a chave se MeshControl/A/B/Init, o endereço
  ou os bytes do cabeçalho mudarem com os mesmos programas, nem como hash e ambiente usam **a mesma versão**.
  `QueueGraphicsTranslation` faz Detach e entrega ambientes aos workers; uma leitura posterior do 3D ou da memória
  para remontar esse estado quebraria a posse declarada. Testar só hashes iguais nos caminhos sem mesh não cobre isso.
  **Fecha quando:** definir gatilhos de atualização dos novos registradores e da memória do cabeçalho, ponto/dono
  da cópia, identidade da chave e transporte desse mesmo estado em ambiente destacado/cache em disco. Se o custo
  for recalcular em todo draw de mesh, declarar/medir esse custo; não imponho um mecanismo específico. Testes devem
  trocar só registrador/cabeçalho mantendo código/endereço de shader e observar chave/estado novo, e manter o snapshot
  antigo estável depois de a origem mudar. É uma lacuna de contrato de memória/identidade, não escolha local de helper.
- **[D] S15-D14 — validação do backend não pode se resumir à ausência de emissão.** O desenho permite não alcançar
  SPIR-V e só declarar isso no relato. Alternativa: preparar ligação mínima do backend para emitir e validar pelo
  menos task e mesh e o epílogo de S15-B3, com os limites do ambiente sintético ditos. O comparador de lowering dos sete
  programas não prova payload/atributos/contagem de primitiva nem módulo válido.
- **[D] S15-D15 — capacidade envolve mais que os dois bits.** Conferir limites de grupos (task presente ou mesh
  sozinho), workgroup, payload, saídas e recursos usados pelos programas; definir recusa explícita para forma que
  exceda o dispositivo, preservando comandos exatos. Não truncar contagem para caber. A referência também desliga
  mesh nativo por padrão em drivers AMD, com comentário de resets/hangs; a tabela de S15.34 não registra essa
  ressalva. Alternativa: delimitar o suporte testado e decidir seleção/falha do caminho por capacidades/driver, com
  rastro. A informação do fork é risco relatado, não medição nossa em AMD; não infiro que a RTX do usuário falhe.

**Respostas às perguntas:** (a) pode aceitar o cabeçalho como hipótese da referência, com tamanho/formato/consumidores
explicitados e evidência que a derrubaria; segunda fonte não é requisito automático. A coerência da cópia é S15-B4.
(b) GLSL/GLASM precisam reconhecer o enum e recusar antes de cair num default/estágio antigo; não precisam emitir
mesh. Testar essa recusa e compilar os switches tocados. (c) alvos, binding de recursos, render condicional e oclusão
são trabalhos de um draw gráfico; devem continuar no caminho existente quando compatíveis. `PrepareDraw` hoje chama
PrepareCounter, Configure, UpdateDynamicStates, NotifySegment, HandleTransformFeedback e CounterEnable antes do draw.
Não transportar cegamente vértices/índices/instâncias/transform feedback: HandleTransformFeedback usa os slots de
tesselação e ativa StreamingByteCount, e esses slots ganham outro sentido no mesh. Listar os passos comuns/pulados e
recusar combinação sem suporte; essa é a decisão pedida no contrato 4, não um porte literal do PrepareDraw do fork.
O grupo do draw na referência vem de MakeDrawParams(..., is_indexed).num_vertices, portanto pode vir do count de
índices: não confundir “não ligar buffers de vértice/índice” com ignorar o count que seleciona os grupos.

**Rodou:** leitura comparada dos caminhos reais e da referência, contratos de memória/sincronização de
architecture-plan 2.2 e diff check. **Não rodou:** nenhum código B4 (só desenho), harness, mutação, SPIR-V, GPU,
MSVC, jogo ou A/B; não repetidos os números do levantamento. Fora do escopo investiguei o estruturador para seguir
a barreira do epílogo: a dependência faltante está em S15-B3, não é auditoria geral dos shaders.

### S15.37 B4: desenho fechado (planejador, 2026-11-12; sobre `66be623`; responde a S15.36)

Substitui S15.34 onde os dois divergem; o resto de S15.34 (problema, referência, o que fica fora, contratos 1, 2, 3 e 5,
M0 e as medidas) continua valendo. **Isto traz mecanismo que o revisor não viu (a convergência das saídas e a releitura do
cabeçalho por draw): delta de desenho antes do código (`AGENTS.md` 2).**

**S15-B3, convergência das saídas (incorporado).** Entra o mecanismo da referência (`structured_control_flow.cpp` do
Fritchii `4f5c531`, `GotoPass` com `converge_exits`, conferido por leitura nesta sessão). Com a opção ligada, `BuildTree`
põe no fim da raiz um rótulo seguido de um único `Return`, e todo bloco de classe `Exit` vira `Goto` incondicional para esse
rótulo em vez de `Return`. A opção é ligada **só** quando o estágio é `Task` ou `Mesh`; nos outros estágios a árvore é a de
hoje. Os epílogos ficam nesse único ponto de saída:
- **mesh:** `OpControlBarrier` de workgroup, depois a publicação das saídas (`SetMeshOutputsEXT` e os atributos), como em
  `emit_spirv_mesh.cpp`, `MeshEpilogue`;
- **task:** `OpControlBarrier` de workgroup, depois `EmitMeshTasksEXT` com a contagem que o programa deixou. Se o programa
  não escreveu contagem nenhuma, são **zero grupos** (task que não emite mesh). A forma vem da referência e é hipótese
  dela; o relato diz onde a contagem é lida.

O retorno de função capturada (`EndClass::Return`, com o `return_label` de hoje) não muda: só o `Exit` converge.
**Testes:** (1) programa de mesh com dois `EXIT` em ramos distintos: a árvore estruturada tem exatamente um `Return` e os
dois `Exit` viram `Goto` para o mesmo rótulo; o mesmo programa como `VertexB` mantém dois `Return`; um programa de task
igual converge. (2) Emissão: o módulo de mesh e o de task têm um único `OpReturn` na função principal, e é o
`OpControlBarrier` do epílogo que vem antes dele (harness de emissão, abaixo). (3) Mutações: `converge_exits` desligado
para mesh derruba (1) e (2); ligado para todos os estágios derruba o caso `VertexB`.

**S15-B4, estado de mesh no hash e no ambiente (incorporado).** Um tipo só, `video_core/mesh_state.h` (cabeçalho puro,
testável fora do emulador): `MeshState { u32 control, shader_a, shader_b, init; bool has_header; std::array<u32, 20>
header; }`, com igualdade e `Hash()`.
- **Dono e ponto da cópia:** `ShaderCache::RefreshStages`, na thread da GPU, monta **um** `MeshState` por chamada,
  quando há programa nativo e `IsMeshEnabled()`: os quatro registradores e, com a posição de geometria ligada, os 80
  bytes lidos do endereço de `reserved[0..1]` dela. Ninguém mais lê esse estado do 3D ou da memória.
- **Identidade:** o `unique_hash` dos programas de task e de mesh é o hash do código combinado com `MeshState::Hash()`
  dessa cópia, como faz a referência. Programa nativo sem mesh e programa Maxwell ficam com o hash de hoje (contrato 1).
- **Transporte:** o ambiente recebe a mesma cópia **por valor** quando é construído, nesse mesmo `RefreshStages`.
  `Detach`/`QueueGraphicsTranslation` levam o valor junto, e os workers nunca releem o 3D nem a memória. O cache em disco
  grava o `MeshState` do ambiente e sobe de versão (contrato 2).
- **Gatilhos de atualização:** (a) **registradores:** `MeshControl` até `MeshInitShader` (`0x114c` a `0x1158`) marcam
  `Dirty::Shaders` na tabela de dirty, como na referência (`dirty_flags.cpp`). O endereço do cabeçalho está nos
  registradores da posição de geometria, e o codador confere se eles já marcam `Dirty::Shaders`; se não marcam, entram na
  tabela. (b) **memória do cabeçalho:** a escrita da CPU nesses 80 bytes não passa por registrador nenhum. Por isso, **em
  cada draw com `IsMeshEnabled()` e programa nativo**, o rasterizador relê os 80 bytes antes de `RefreshStages` e compara
  com o `MeshState` da última atualização. Se forem diferentes, marca `Dirty::Shaders`. **Custo declarado:** num draw de
  mesh, uma leitura de 80 bytes e uma comparação; em todo draw, um teste do bit `MeshControl`. Medido na rodada (linha
  `[Mesh]`: draws de mesh por segundo e releituras que mudaram algo).
- **Testes** (harness novo do `mesh_state.h`, `tools/mesh-state-harness`): o hash muda quando muda só um dos quatro
  registradores, só uma palavra do cabeçalho ou só `has_header`, com o mesmo código; a cópia guardada não muda quando a
  origem muda depois; a decisão de releitura (`NeedsRefresh(last, now)`) marca quando o cabeçalho difere e não marca
  quando é igual. Mutações: tirar o cabeçalho do hash; comparar só os registradores na releitura; guardar uma referência
  em vez da cópia.

**Contrato 4, com a resposta (c) do revisor.** O draw de mesh passa pelo que é de um draw gráfico: alvos, `Configure`,
estados dinâmicos, binding de recursos, render condicional e queries (`PrepareCounter`, `NotifySegment`,
`CounterEnable`). Pula a ligação de vértices e de índices e as instâncias. Com **transform feedback ligado**, o draw de mesh
é **recusado** com motivo e contador, porque `HandleTransformFeedback` usa as posições de tesselação, que no mesh têm outro
sentido. O número de grupos é `MakeDrawParams(..., is_indexed).num_vertices`, como na referência: pode vir da contagem de
índices, e não se ignora essa contagem. O relato lista o que o draw comum faz e o que foi pulado.

**S15-D14 (incorporada).** Harness de emissão com o Sirit, no molde de `tools/native-hmma-harness`: emite um módulo de
task e um de mesh com o epílogo e os passa pelo `spirv-val` quando houver; o relato diz o que o ambiente sintético não
cobre.

**S15-D15 (incorporada).** Na criação do pipeline, o programa é conferido contra os limites do dispositivo:
`maxTaskWorkGroupSize`, `maxMeshWorkGroupSize`, `maxTaskPayloadSize`, `maxMeshOutputVertices`,
`maxMeshOutputPrimitives` e a memória compartilhada. Pipeline que excede é recusado com motivo e contador. No draw, uma
contagem de grupos acima de `maxTaskWorkGroupCount` (ou de `maxMeshWorkGroupCount` sem task) é recusada com motivo e
contador, nunca truncada. **Driver AMD:** a referência desliga o mesh nativo por padrão nos drivers da AMD (comentário de
resets e travamentos, relato dela) e cai na emulação por compute, que aqui não entra. Aqui, num driver AMD o draw de mesh é
recusado com motivo, com uma linha no log; o suporte testado é NVIDIA (a placa do usuário). Isso cai se alguém testar AMD.

**Ordem dos commits (substitui a de S15.34):** (1) registradores, `IsMeshEnabled` e a tabela de dirty; (2) estágios
`Task`/`Mesh` no `Shader::Stage`, com GLSL e GLASM recusando antes de qualquer `default` (resposta (b), com teste da
recusa); (3) lowering para o `0xefc0` e o frontend; (4) `converge_exits` no estruturador (S15-B3); (5) backend SPIR-V com
os epílogos e o harness de emissão; (6) `mesh_state.h`, o hash, o ambiente e o cache em disco, com o harness (S15-B4);
(7) pipeline, limites (D15) e draw (contrato 4); (8) linha `[Mesh]`.

**Alvo de Vulkan (usuário, 2026-11-12: "compatibilidade com Vulkan 1.3 pra cima").** O caminho de mesh é a extensão
`VK_EXT_mesh_shader` sobre Vulkan 1.3. Os módulos de task e mesh são SPIR-V 1.4 ou mais (o 1.3 já aceita), com
`SPV_EXT_mesh_shader`. Placa 1.3 sem a extensão (ou sem `taskShader`/`meshShader`) recusa o draw de mesh com motivo e
contador (contrato 3), e o resto do jogo segue igual. Nada do caminho novo pede mais que 1.3 mais essa extensão.

### S15.38 Relato: B4 passos 1 a 3 e as duas formas de shift escondidas atrás do `ISBERD` (planejador no papel de codador, a pedido do usuário, 2026-11-12; `0f89289..853810b`)

Feito **antes do parecer do delta S15.37**, a pedido do usuário. Os passos 1 a 3 não dependem dos pontos do delta
(S15-B3 e S15-B4 são os passos 4 a 6); o revisor vê tudo junto no diff (`AGENTS.md` 2).

- **Passo 1, `0f89289`:** `MeshControl`, `MeshShaderA`/`B`, `MeshInitShader` e `IsMeshEnabled()` em `maxwell_3d.h`. Os
  quatro marcam `Dirty::Shaders` (tabela 1, `dirty_flags.cpp`). **Conferido para S15.37 (b):** a posição de geometria, onde
  mora o endereço do cabeçalho, já marca `Dirty::Shaders` pelo bloco `pipelines` da tabela 0. Sem teste próprio: são só
  declarações, e nada as lê ainda. O primeiro leitor é o passo 6, que traz o teste.
- **Passo 2, `88a65d5`:** `Stage::Task` e `Stage::Mesh` (fora de `MaxStageTypes`, como `VertexA`).
  `backend/stage_support.h` (`RefuseTaskAndMesh`) é chamado na entrada do GLSL e do GLASM. O Vulkan mapeia os dois
  estágios para os bits de task e mesh. Teste: os dois estágios recusam e os sete antigos passam. Mutação: tirar `Task` da
  recusa derruba o teste.
- **Passo 3, `3067a67`:** fora da geometria, `ISBERD`/`ISBEWR` viram o `0xefc0` (codificação do Fritchii `4f5c531`). O
  frontend (`ISBE_nx2`) gera `IsbeRead`, `IsbeWriteAttribute`, `IsbeWriteMapU8` e `IsbeWriteMapU32` em task e mesh e recusa
  em qualquer outro estágio. GLSL e GLASM têm esboços (nunca alcançados). O SPIR-V recusa até o passo 5
  (`emit_spirv_mesh.cpp`, novo). **Suposição da referência:** o `.SKEW` (bit 78) vai no campo e não é lido. Testes com as
  palavras reais (uma leitura, duas escritas), as seis recusas, cada uma por uma regra só, e o `ISBEWR` na geometria; e o
  frontend nos três destinos de escrita e na recusa fora de task/mesh. Mutações: aceitar a região 1, tirar o `.O` do
  campo, tirar a guarda de estágio: cada uma derruba por asserção.
- **Formas escondidas, `853810b`:** com o `ISBERD` resolvido, três dos sete programas paravam em `SHF.R.U32` com shift
  em registrador uniforme (`0xc19`) e depois em `SHF.R.U64` com imediato (a palavra baixa do funnel). O `0xc19` entrou no
  caso `0x219`/`0xa19` que já existia, com o mapeamento uniforme daqui. Os casos `0x219` e `0xa19` ficaram idênticos (o
  Fritchii reescreveu esse caso, e a reescrita **não** foi portada). O funnel é o ramo do Fritchii no começo do
  `case 0x819`. Testes de valor com as palavras reais (shifts de 0 a 63 no primeiro, de 0 a 32 no segundo). Mutações:
  registrador cru em vez do uniforme, sem o ramo, palavras trocadas: cada uma derruba por asserção.

**Comparador** (`drv.cpp` com `barrier_noop_fallback`, todas as chegadas do zip): **66 de 66 programas baixam** (Ocarina 63,
Bananza 1, Kirby 2). Antes desta série eram 58, mais o do Bananza com o B5. Baixar não prova imagem: os programas de
task/mesh só rodam depois dos passos 4 a 8.

**Harness:** `ir_suite.sh` por área: os casos de task/mesh e do buffer de estágio (6 casos, 72 asserções); os de shift
(23 casos, 33.285 asserções); os de barreira (9 casos, 154 asserções, no B5). A suíte `[native-shader]` inteira não roda
nesse harness: para nos dois casos que alcançam o `TranslateProgram` não ligado ("actual shader frontend" e
"reconvergence register names", ambos preexistentes, linha 901 do registro). `msvc-check` sobre cada commit: 0 achados (os
`.inc` só compilam dentro de quem os inclui).

**Falta:** os passos 4 a 8 (estruturador, SPIR-V, estado de mesh, pipeline e draw, linha `[Mesh]`), depois do parecer do
delta S15.37.


### S15.39 Parecer do diff B5 sobre `a64d908` (revisor, 2026-11-12)

**Veredito: aprovado como extensão da mitigação. [B] abertos: nenhum.** Peça `e629322`, desenho S15.33 aprovado em
S15.35, relato na caixa e validation-log. Só esta extensão do B2b.

**Verificado por leitura:** LowerToMaxwell mantém sucesso/off antes do retry; a lista passa de duas a três mensagens,
com `native unclosed reconvergence scope`. Motivo/offset continuam sendo preservados pelo mesmo caminho. O teste com
as palavras reais do Bananza exige a recusa Tokens no EXIT, a recusa em off e o resultado NoOp com a recusa original;
o T3 mantém as outras recusas fechadas. A tradução e o tratamento de EXIT/descarte/BRA não foram alterados no pass;
a extensão reaproveita o comportamento do NoOp já aprovado. A chave e o protocolo de cache constam em env-switches.

- **[D] S15-D18 — texto da lista de recusas:** o comentário de RequireTokenRefusal e as notas da política ainda falam nas duas recusas do B2b;
  alinhar à terceira mensagem quando tocar esses textos. A seleção efetiva está correta; não é bloqueante.
- **Fora do diff:** nada. S15-D13 continua: colher custo/controle on/off mesmo se a imagem não mudar, cache retirado.

**Rodou:** só leitura e diff check. **Não rodou:** não repetidos 9 casos / 154 asserções de barreira, as duas mutações
por asserção e msvc-check 2/2 sem achados relatados; comparador da cópia local em S15.33 não foi reexecutado. Sem novo
SPIR-V, MSVC ou jogo. Bananza até a caverna e imagem/custo seguem no Windows antes do main.

### S15.40 Parecer do delta de desenho S15-B3/B4 sobre `a64d908` (revisor, 2026-11-12)

**Veredito: aprovado. S15-B3 e S15-B4 fechados no desenho; [B] abertos no delta: nenhum.** Peça S15.37, contra
S15.36. O código dos passos 4 a 8 ainda terá revisão própria. Não é aceite da implementação futura nem do jogo.

**S15-B3 (verificado no desenho e por leitura da referência):** converge_exits é restrito a Task/Mesh, reúne Exit
num só rótulo/Return da árvore e mantém Return de função capturada separado; epílogos coletivos têm barreira e
publicação. Task sem contagem emite zero grupos, comportamento agora exigido e que a implementação deve inicializar
explicitamente. Os casos com saídas em ramos diferentes e VertexB protegem o mecanismo, sem exigir executor geral.
O harness de emissão com Sirit deixa de ser opcional quanto a emitir os módulos; limites do sintético e spirv-val
quando disponível continuam explícitos. Isso fecha a dependência omitida do estruturador no rascunho.

**S15-B4 (verificado no desenho contra RefreshStages/Detach):** MeshState por valor identifica control/A/B/init,
presença e conteúdo do cabeçalho; hash e ambiente recebem a mesma cópia. A tabela de dirty cobre registradores e
endereço, e a detecção por draw cobre a mudança dos bytes sem escrita de registrador. Workers/cache em disco
transportam o valor; não remontam estado lendo o 3D. Os testes positivos de mudança de estado, NeedsRefresh e cópia
estável completam os testes negativos sem mesh. É um contrato suficiente para implementar; a fiação real ainda deve
ser conferida no diff, inclusive cache quente após mudança apenas do cabeçalho.

- **[D] S15-D16 — esclarecer a leitura de detecção e o custo.** O texto diz “ninguém mais lê” depois de dar a cópia a
  RefreshStages, mas também prevê releitura pelo rasterizador antes dele. Pelo mecanismo descrito são duas funções:
  detecção e construção da cópia canônica de hash/ambiente. Alternativa: deixar explícita essa separação ou passar a
  amostra já lida. Se houver duas leituras, o custo é 80 bytes por draw mais a leitura em atualização, não só 80 em
  todas as circunstâncias. Nenhuma delas pode tornar hash e ambiente de versões diferentes; S15-B4 já exige isso.
- **[D] S15-D17 — teste do terminador deve distinguir ASL e módulo final.** No ASL é adequado exigir um Return
  comum. No SPIR-V final de task, EmitMeshTasksEXT é terminador: a referência `emit_spirv.cpp`, PatchMeshInstructions,
  substitui os dois stores marcadores **e o OpReturn** por OpEmitMeshTasksEXT. Portanto a frase do teste (2) que exige
  um OpReturn também no módulo de task deve ser alinhada ao mecanismo: barreira/epílogo único seguido de
  EmitMeshTasksEXT, sem Return adicional nesse caminho; mesh mantém seu terminador de retorno apropriado. Isso é
  ajuste do oráculo, não mudança da convergência aprovada nem pedido de mecanismo novo. Não aceitar teste que só
  conte o Return antes do patch e anuncie cobertura do módulo serializado.

**D14/D15 e Vulkan 1.3:** incorporadas no desenho: emissão mínima, limites/refusa sem truncar grupos e recusa
explícita em AMD enquanto o porte não inclui fallback. Vulkan 1.3 + VK_EXT_mesh_shader e SPIR-V 1.4 ou mais são
compatíveis para o caminho novo; testar com alvo Vulkan 1.3 no validator e não deixar o emissor escolher uma versão
posterior sem conferir. Isso não muda automaticamente o requisito de versão do emulador inteiro. Os limites devem
ser aplicados integralmente ao pipeline/draw (tamanho e produto de invocações, grupos por eixo/total e memória),
quando a implementação os materializar. Não é autorização para clamping de comandos.

**Rodou:** leitura do delta e dos pontos de atualização/snapshot atuais; releitura de TaskEpilogue e
PatchMeshInstructions na tag Fritchii fritchii-v5.8.4 (`4f5c531`); diff check. **Não rodou:** desenho sem código
destes mecanismos, sem harness novo, mutações, emissão/validação SPIR-V, driver, MSVC, jogo ou A/B. Não reabri o resto
de S15.34; as deixas não voltam como rodada própria, o planejador decide e a revisão do diff confere.

### S15.41 Parecer do diff B4 passos 1 a 3 e shifts sobre `a64d908` (revisor, 2026-11-12)

**Veredito: aprovado nesta etapa. [B] abertos: nenhum.** Peças `0f89289`, `88a65d5`, `3067a67`, `853810b`, relato
S15.38. A entrega antecipada foi autorizada pelo usuário; não implementa os mecanismos de S15-B3/B4 nem conclui B4.

**Verificado por leitura:** offsets de mesh são índices de palavra (endereço/4) e FillBlock da tabela 1 cobre as
quatro palavras contíguas; o bloco pipelines da tabela 0 já cobre o endereço da posição de geometria. IsMeshEnabled
apenas consulta o bit. Task/Mesh são acrescentados sem renumerar os sete enums antigos/MaxStageTypes; GLSL e GLASM
chamam a recusa no início, antes de criar seu contexto. Vulkan recebe os dois bits de estágio; nenhum ambiente ainda
produz esses estágios no caminho do jogo, e o backend SPIR-V novo recusa os acessos até a etapa de emissão.

O lowering preserva a via geometry de ISBERD, recusa ISBEWR nela e codifica os campos da via nova em 0xefc0, como a
referência. Decode reconhece o pseudo-op; o frontend só o aceita em Task/Mesh e constrói endereço/IR das três
escritas e da leitura. As escritas são marcadas com efeitos no IR, protegendo-as da eliminação por falta de uso.
Os stubs dos backends não fingem sucesso. Os testes conferem a palavra emitida, Decode, recusas específicas e a
seleção dos opcodes do IR/guarda de estágio. A hipótese da referência sobre SKEW ignorado está declarada; não é
promovida a semântica comprovada por este parecer.

O 0xc19 usa uniform_register local, conservando os caminhos 0x219/0xa19; o teste distingue UR4 de R4 e confere o
resultado para shifts abaixo/acima de 32. O ramo U64 baixo de 0x819 só entra na forma nova com imediato até 32,
sem tocar o ramo antigo aceito; a palavra Maxwell coincide com a receita da referência. O teste usa o valor U64
concatenado como oráculo independente, incluindo 0/32 e pares assimétricos. Os shifts são tradução reutilizável,
sem condição pelo jogo. O backend de task/mesh ainda não existe e “66/66 baixam” não é evidência de saída gráfica.

**[D] novo:** nenhum nesta etapa. **Fora do diff:** não reabri os backends inteiros nem a cobertura geral dos sete
estágios antigos. A política de cache/identidade do B4 continua reservada à etapa 6.

**Rodou:** leitura do diff completo, testes e integração CMake/opcodes, comparação com os casos do lowering do
Fritchii 4f5c531, diff check. **Não rodou:** nenhuma repetição do ir_suite relatado: task/mesh/buffer 6 casos / 72
asserções, shifts 23 casos / 33.285 asserções; sete mutações por asserção (1+3+3); comparador 66/66, msvc-check sem
achados por commit. Sem suíte completa, pelo limite de ligação declarado em S15.38; sem GPU, backend novo executado,
build MSVC ou jogo. Antes do main, faltam terminar B4, revisar os diffs restantes e validar no Windows.

### S15.42 Decisões sobre as deixas S15-D16 a S15-D18 (planejador, 2026-11-12; sobre os pareceres de `26a7352`)

- **S15-D16, incorporada.** Uma leitura só por draw de mesh. Antes de `RefreshStages`, o rasterizador lê os 80 bytes do
  cabeçalho (com `IsMeshEnabled()` e programa nativo) e compara com o `MeshState` da última atualização; se diferem,
  marca `Dirty::Shaders`. A amostra lida é **passada** ao `RefreshStages`, que monta a cópia canônica com ela e com os
  registradores, sem ler a memória de novo. Assim, detecção e cópia usam os mesmos bytes, e hash e ambiente nunca saem de
  versões diferentes. Custo: 80 bytes e uma comparação por draw de mesh, mais nada na atualização.
- **S15-D17, incorporada** (o oráculo do teste (2) de S15.37 muda). No ASL: um `Return` comum, alcançado por todos os
  `Exit`. No módulo SPIR-V final: **mesh** termina com barreira, publicação das saídas e `OpReturn`; **task** termina
  com barreira e `OpEmitMeshTasksEXT`, que é o terminador, **sem** `OpReturn` nesse caminho (como o
  `PatchMeshInstructions` do Fritchii troca os marcadores e o `OpReturn`). O teste confere o módulo serializado, não só
  a contagem antes da troca.
- **S15-D18, feita** (`git log` desta seção): o helper `RequireTokenRefusal` de `native_shader.cpp` também tinha as
  duas mensagens fixas, não só o comentário, e passou a incluir a terceira. Os comentários de `policy_registry.h` e de
  `shader_environment.cpp` dizem as três. `ir_suite.sh '*arrier*,*ancellation*,*open reconvergence scope*'`: 17 casos,
  500 asserções. `msvc-check`: 0 achados.

### S15.43 Relato: B4 passo 4, convergência das saídas (planejador no papel de codador, 2026-11-12; `10f0c48`)

`GotoPass` ganhou `converge_exits`. Ligado, ele põe um rótulo e um `Return` únicos no fim da raiz e troca todo `Exit` por um
`Goto` incondicional para esse rótulo. `BuildASL` liga a opção só para `Task` e `Mesh` (como o Fritchii `4f5c531`). Teste,
com o oráculo de ASL de S15-D17: `@P0 EXIT` e `EXIT` dão 1 `Return` em mesh e em task e 2 em `VertexB` e em `Fragment`
(`BuildASL` chamado direto, porque o `TranslateProgram` não roda no `ir_suite`). Mutações: nunca convergir derruba o caso
de mesh, convergir em todo estágio derruba o de `VertexB`, ambas por asserção. `msvc-check`: 0 achados. O módulo SPIR-V
final (barreira, saídas e terminador de cada estágio) é o teste do passo 5.

**Próximo: passo 5** (S15.37): porte de `emit_spirv_mesh.cpp` e das partes de `spirv_emit_context.cpp`, `emit_spirv.cpp`
e `emit_spirv_special.cpp` do Fritchii `4f5c531` que tratam task e mesh (execution model, payload, saídas por vértice e
por primitiva, `SetMeshOutputsEXT`, o `PatchMeshInstructions` que troca o `OpReturn` da task por
`OpEmitMeshTasksEXT`), com SPIR-V 1.4 ou mais para esses módulos. Também o harness de emissão com o Sirit
(S15-D14), no molde de `tools/native-hmma-harness`, com o oráculo de S15-D17 sobre o módulo serializado.

### S15.44 B4, passos 5 a 8: desenho de execução, com o desempenho como critério (planejador, 2026-11-12; rascunho para revisão; sobre `e6fedb7`)

Detalha S15.37 (aprovado em S15.40, com S15.42) para o codador. **Base:** Fritchii `fritchii-v5.8.4` (`4f5c531`), só o
caminho nativo com `VK_EXT_mesh_shader`. **Pedido do usuário (2026-11-12):** portar pensando em desempenho, melhorando o
código deles onde ele gasta à toa e adaptando ao nosso. Cada melhoria abaixo (P1 a P6) diz o que a referência faz, o que
muda aqui, por quê, e a medida que mostra o efeito. Grau: leitura do código da referência nesta sessão; nada do Fritchii
foi executado.

#### Passo 5: tradução e emissão SPIR-V

**5a. `MeshInfo` e o programa** (`shader_info.h`, `translate_program.cpp`; referência: `translate_program.cpp` 418-450 e
496-510). `MeshInfo { payload_words, max_vertices, max_primitives, topology, vertex_lines, primitive_lines }`, preenchido
a partir de `SET_MESH_SHADER_A` (topologia 3:0, vértices 12:4, primitivas 22:13), de `SET_MESH_SHADER_B` (threads do mesh
25:20) e de `SET_MESH_INIT_SHADER` (threads da task 5:0, linhas 20:12 e 30:22). Também entram as linhas de atributo do SPH
(vértice) e do cabeçalho de primitiva. Essas leituras saem do `MeshState` do ambiente (S15.37), nunca do 3D. Topologia
diferente de 0, 1 e 4 recusa com a mensagem e o valor. O tamanho do workgroup vem das threads. A base dos storage buffers
NVN é `0x110` para task (posição do vértice) e `0x310` para mesh (posição da tesselação). `info.is_task`/`is_mesh`.

**5b. Contexto de emissão** (`spirv_emit_context.cpp`). Execution model `TaskEXT`/`MeshEXT`, capability `MeshShadingEXT`,
extensão `SPV_EXT_mesh_shader`, **módulo em SPIR-V 1.4 ou mais** nesses dois estágios (alvo de Vulkan 1.3, fim de
S15.37). Os outros estágios mantêm a versão de hoje. Execution modes: `LocalSize`, `OutputVertices`,
`OutputPrimitivesEXT`, `OutputPoints`/`OutputLinesEXT`/`OutputTrianglesEXT`. Payload da task em `TaskPayloadWorkgroupEXT`.
Regiões do mesh (atributos e mapa) em memória de grupo. Saídas por vértice em arrays de `max_vertices` e por primitiva em
arrays de `max_primitives` com `PerPrimitiveEXT`, mais o builtin de índices da topologia.

**5c. Fragmento depois de um mesh.** `RuntimeInfo` ganha a máscara das entradas genéricas escritas por primitiva (como
`per_primitive_generics` da referência). O fragmento as declara com `PerPrimitiveEXT` e, só nesse caso, com a capability e
a extensão. Fragmento depois de vértice ou geometria não muda (teste de módulo igual).

**5d. Emissão** (`emit_spirv_mesh.cpp`, que existe desde o passo 3). `EmitIsbeRead`, `EmitIsbeWrite*`, prólogo (zera a
contagem de primitivas) e os epílogos de S15.37, no único `Return` do passo 4. **`OpSetMeshOutputsEXT` e
`OpEmitMeshTasksEXT`:** o codador confere se o nosso Sirit já os tem. Se tiver, emite direto. Se não tiver, porta o
`PatchMeshInstructions` da referência (marcadores `OpStore` trocados no binário) com o teste de S15-D17 sobre o módulo
serializado.

**O que a referência faz e muda aqui (desempenho):**

- **P1. Saídas podadas pelo fragmento (maior ganho esperado).** A referência declara e copia no epílogo **todas** as
  linhas que o SPH e o cabeçalho de primitiva nomeiam (`CopyLines`, um load de memória de grupo e um store de saída por
  linha, por vértice até `max_vertices` e por primitiva até a contagem). Aqui o `MakeRuntimeInfo` do mesh recebe as
  entradas genéricas que o fragmento do mesmo pipeline lê. Isso já é possível: `vk_pipeline_cache.cpp` traduz todos os
  estágios antes de emitir qualquer um (o laço de `TranslateProgram` vem antes do de `EmitSPIRV`, conferido nesta
  sessão). Só se declaram e copiam: as genéricas que o fragmento lê, a posição, e os builtins que o rasterizador consome
  quando o programa os escreve (camada, viewport, distâncias de clip, tamanho de ponto em pontos). Uma linha escrita e não
  lida deixa de custar load, store e banda de saída. **Medida:** linhas declaradas contra linhas que o programa escreve,
  por pipeline de mesh, na linha `[Mesh]`; tempo de quadro no Ocarina.
- **P2. Endereço constante sem conta em execução.** A referência faz `OpUMin` (clamp) e shift em todo acesso ao buffer de
  estágio, mesmo com endereço imediato (`Ra = RZ`, a forma de quase todas as palavras do zip). Aqui as funções recebem o
  `IR::Value` do endereço. **Imediato dentro da região:** índice constante, sem `OpUMin` nem shift. **Imediato fora da
  região:** recusa na tradução, com a mensagem (a referência prende em silêncio no último word). **Endereço dinâmico:**
  mantém o clamp, porque acesso fora de memória de grupo é indefinido. É um relaxamento de dado lido pelo shader, declarado
  aqui, e sem contador possível em execução.
- **P3. Leitura do mesh com endereço constante.** A referência carrega a palavra do payload e faz `OpSelect` com o índice do
  workgroup em toda leitura. Aqui, com endereço imediato 0 o resultado é o índice do workgroup, sem load. Com imediato
  diferente de 0, é o load direto, sem select.
- **P4. Mapa de primitivas.** A referência guarda o mapa (bytes de índices) com uma palavra de 32 bits por byte: escrita
  sem corrida sem precisar de atômico, ao custo de 4 vezes a memória de grupo do mapa. **Fica como está nesta entrega**,
  porque a forma de 8 bits pede `workgroupMemoryExplicitLayout8BitAccess` e outro layout. A linha `[Mesh]` diz os bytes de
  memória de grupo por programa de mesh, contra `maxMeshSharedMemorySize`. Se passar de metade do limite, a forma de 8 bits
  entra como item, com a medida.
- **P5. Sem a emulação nem o "draw base".** Não se portam o caminho por compute (`mesh_as_compute`, arenas, busca do
  grupo) nem a push constant de primeiro grupo da referência (`EDEN_NX2_MESH_FIRST`, opt-in e desligada por padrão lá). No
  caminho padrão deles o primeiro vértice do draw é ignorado, e aqui também, **com contador**: draws de mesh com
  `first != 0` na linha `[Mesh]`. Suposição da referência, declarada. Se o contador não der zero no Ocarina, a push
  constant entra como item.
- **P6. Nada de custo fora dos estágios novos.** Os ramos de task/mesh no contexto e na emissão ficam atrás de
  `stage == Task/Mesh`. O módulo de todo outro estágio é byte a byte igual ao de antes (teste: hash do SPIR-V de um
  vértice, de uma geometria e de um fragmento sem mesh, iguais antes e depois).

**Testes do passo 5:** harness de emissão com o Sirit (S15-D14, molde de `tools/native-hmma-harness`), com um programa de
task e um de mesh do zip, já baixados e traduzidos. Oráculos: (a) S15-D17 sobre o módulo serializado (mesh: barreira,
`OpSetMeshOutputsEXT`, saídas, `OpReturn`; task: barreira e `OpEmitMeshTasksEXT` como terminador); (b) `spirv-val` com
`--target-env vulkan1.3`, quando houver; (c) P1: com um fragmento que lê só a genérica 0, o mesh declara a posição e a
genérica 0 e nenhuma outra; (d) P2: um acesso com endereço imediato não gera `OpUMin`, um dinâmico gera, um imediato fora
da região recusa; (e) P3: a leitura do endereço 0 não carrega o payload; (f) P6, acima. Mutações: tirar a poda; manter o
`OpUMin` no imediato; trocar o terminador da task por `OpReturn`; tirar o `PerPrimitiveEXT` do fragmento.

#### Passo 6: estado de mesh

Como S15.37 e S15-D16 (S15.42): `video_core/mesh_state.h`, a cópia em `RefreshStages` a partir da amostra lida pelo
rasterizador, o hash só em task e mesh, o transporte por valor no ambiente e no cache em disco (versão nova), e o harness
`tools/mesh-state-harness`. **Desempenho:** um teste de bit por draw (`MeshControl`) em todo draw; os 80 bytes e a
comparação só em draw de mesh; `RefreshStages` só quando algo mudou, como hoje. O teste de bit fica antes de qualquer
outra conta do mesh, para que o FE, o Bananza e o Pokopia paguem só ele.

#### Passo 7: pipeline e draw

- **Dispositivo:** `VK_EXT_mesh_shader` ligado quando presente, com `taskShader` e `meshShader` e mais nada da extensão
  (`multiviewMeshShader` e `primitiveFragmentShadingRateMeshShader` ficam desligados, porque não são usados). Ponteiro de
  `vkCmdDrawMeshTasksEXT`. Limites de S15-D15 lidos uma vez, na criação do dispositivo.
- **Pipeline:** é de mesh quando um dos programas é task ou mesh. Sem estado de entrada de vértices, de montagem nem de
  tesselação. Estágios task (se houver), mesh e fragmento. `IsMeshPipeline()` é um `bool` guardado na criação. A chave não
  ganha campo: os hashes dos programas já carregam o estado de mesh (S15.37). Limites (S15-D15) conferidos na criação:
  acima deles, o pipeline é recusado com motivo e contador.
- **Draw** (contrato 4 com a resposta (c), S15.37): no começo do draw, `pipeline->IsMeshPipeline()`. Sendo de mesh, o
  draw passa por alvos, `Configure`, estados dinâmicos, binding de recursos (uniform, storage, texturas), render
  condicional e queries; **não** liga buffers de vértice nem de índice (nem os sincroniza). Isso faz o draw de mesh mais
  barato que um draw comum na thread de trás. Grupos = `MakeDrawParams(..., is_indexed).num_vertices`. Recusas com motivo e
  contador: sem a extensão, driver AMD, indireto, transform feedback ligado, grupos acima do limite (sem truncar).
- **Assíncrono:** o pipeline de mesh segue o caminho de compilação assíncrona dos outros. Enquanto não fica pronto, o
  draw é pulado como os outros, e conta no mesmo contador de hoje.

**Testes do passo 7:** o que não compila na nuvem (`vk_*`) passa pelo `msvc-check` e pela rodada. O que for lógica pura
(classificar o pipeline, as recusas do draw por motivo, a conta de grupos contra o limite) vai para um cabeçalho puro com
teste, no molde de `clear_cover.h`.

#### Passo 8: linha `[Mesh]`

Por relatório, atrás de `BackStats::Enabled()`: pipelines de mesh criados (com task e sem), recusados por motivo; draws de
mesh por segundo e grupos por segundo; draws recusados por motivo; draws com `first != 0` (P5); releituras do cabeçalho
que mudaram algo (S15-D16); por pipeline novo, uma linha com linhas escritas contra declaradas (P1) e bytes de memória de
grupo (P4). Com as estatísticas desligadas, custo zero além do teste de bit do passo 6.

#### Medidas no Windows (depois dos passos 5 a 8)

Ocarina cabana e campo, `base`, cache fora do lugar: recusas de `ISBERD` em zero, linha `[Mesh]` com pipelines e draws,
imagem contra a captura do Fritchii e contra M0. **Desempenho:** tempo de quadro e trás por draw contra a partida anterior.
Desenhar mais custa: o custo vai para o saldo do Ocarina, com P1 e P4 lidos na linha `[Mesh]`. Se possível, o Fritchii na
mesma vista (C-R), porque com P1 a P3 o nosso epílogo deve custar no máximo o deles. FE, Bananza e Pokopia: `[Mesh]` com
zero pipelines e quadro sem mudança além do ruído (só o teste de bit).

#### O que não entra e por quê

A emulação por compute (placa sem a extensão: recusa com motivo); o caminho de driver AMD (recusa com motivo; relato de
travamento na referência); o draw indireto de mesh (a referência também recusa); a push constant de primeiro grupo (P5);
GLSL e GLASM (recusam na entrada, passo 2). **Aproveitar a obra (`AGENTS.md` 4):** o levantamento de `perf-ledger.md` 8
(API do Vulkan, outra sessão) não tem item nesta área; P1 a P6 são as otimizações desta obra.

#### Perguntas para a revisão

(a) P1: a lista de builtins que a poda sempre mantém está completa para o rasterizador (camada, viewport, clip, tamanho de
ponto, posição)? (b) P2: recusar o imediato fora da região, em vez de prender como a referência, pode recusar programa que
roda no console? A alternativa seria prender com contador na tradução. (c) Passo 7: algum passo do draw comum que o mesh
precise e que esteja fora da lista?


### S15.45 Parecer do desenho dos passos 5 a 8 sobre `b3acd9f` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] aberto: S15-B5.** Peça S15.44; novas decisões P1 a P6 e detalhamento de S15.37/42.
Não reabri a convergência/posse já aprovadas. Este parecer responde às três perguntas; volta só o delta de S15-B5 e o
que ele tocar, não o desenho inteiro. As deixas são decididas pelo planejador no fechamento.

**(a) P1 — a lista não está completa.**
- **[B] S15-B5 — preservar só genéricas lidas e builtins do rasterizador perde PrimitiveId lido pelo fragmento.**
  (Verificado por leitura) `IR::Attribute` inclui PrimitiveId; `spirv_emit_context.cpp`, DefineInputs, o declara
  como entrada quando info.loads o pede. Na referência fritchii-v5.8.4 (`4f5c531`), DefineMeshOutputs/target
  trata PrimitiveId como saída por primitiva, com PerPrimitiveEXT, além de Layer e ViewportIndex.
  Em P1, PrimitiveId não é genérica e não é builtin consumido pela rasterização da lista; portanto pode ser podado
  embora o fragmento precise do valor escrito pelo mesh. Caso verificável: cabeçalho escreve PrimitiveId com valor
  próprio, fragmento lê PrimitiveId e nenhuma genérica. A interface precisa conservar esse valor, não inventar ID
  sequencial nem deixar entrada sem produtor.
  **Fecha quando:** a regra conserva também builtins consumidos pelo fragmento, em particular PrimitiveId, e o
  teste de poda cobre esse caso, além do teste da genérica 0. Definir o tratamento das demais linhas não genéricas
  do cabeçalho: conservar as suportadas, ou recusar explicitamente a forma sem suporte; não apagá-las por default
  como se fossem genéricas mortas. A mutação que retira PrimitiveId da regra deve derrubar a asserção.

Posição, camada, viewport, clip e tamanho de ponto em pontos continuam necessários conforme o estado/programa.
PrimitivePoint/Line/TriangleIndicesEXT e a contagem de primitivas são a estrutura de emissão, não saídas mortas pelo
fragmento. Não acrescento CullDistance ou CullPrimitiveEXT sem codificação/IR identificados: se aparecerem no porte,
precisam de mapeamento ou recusa própria. A lista atual do nosso IR tem também ViewportMask e VprsTableIndex;
verificar suporte/efeito ao encontrar essas linhas. ClipDistance está no nosso IR mas o target de mesh da referência
lida não o implementa: “manter clip” precisa de emissão real ou de recusa, não só de manter um nome na máscara.

- **[D] S15-D19 — P1 deve podar a interface, preservando o layout interno.** A referência endereça atributos por
  grupo de 32 e pelo número original de linhas (CopyLines e acessos ISBE). Alternativa: manter a lista/layout
  canônicos e omitir só variáveis e cópias de saída, ou provar uma remapagem completa. Encolher a lista e reutilizar
  o índice/stride antigo muda os valores. Testar poda de uma linha intermediária com outra linha viva depois dela.
  A dependência do fragmento cabe no RuntimeInfo do pipeline: o código atual traduz todos os programas antes de
  emitir e a chave já contém o hash do fragmento. Não transformar isso num cache de módulo de mesh independente
  do consumidor. A máscara PerPrimitiveEXT do fragmento também deve corresponder à interface efetivamente conservada.

**(b) P2 — recusa pode ser um limite de suporte; não é prova do console.**
- **[D] S15-D20 — a diferença de comportamento precisa ser explícita.** Recusar constante fora da região pode
  recusar um programa que funcione no console (por exemplo, acesso num ramo que não ocorre nesta execução, ou
  comportamento de limites do hardware que ainda não conhecemos). A referência prender no último word não prova
  que esse seja o hardware; em escrita, o clamp pode ainda sobrescrever dado válido. Ambas as decisões cabem como
  suporte conservador ou aproximação declarada, respectivamente; não são só eliminação de OpUMin.
  Se mantiver recusa: informar opcode/região/endereço/limite e conferir que os programas-alvo não ganham recusa nova.
  Se mantiver o clamp da referência também no imediato: log/contador de **acessos traduzidos com clamp constante**,
  sem dizer que o ramo executou. O contador em execução pode faltar; o de tradução é possível.

Para imediatos dentro da região, especializar como em P2/P3 é coerente com a receita da referência: o acesso mesh
em endereço 0 devolve o índice do grupo e pode eliminar o load, e os outros acessos podem usar índice constante.
Os limites e a unidade devem ser por operação: payload/atributos usam endereço de byte convertido a word; mapa U8
usa byte; `EmitIsbeWriteMapU32` da referência trata **endereço 3 como contagem de primitivas**, não como store U32
comum no array. Não submetê-lo a uma regra genérica de alinhamento/bounds que recuse a forma aceita.
Testar primeiro/último endereço válido, o primeiro fora e essa forma especial, com o tamanho derivado de MeshInfo;
conservar layout/tamanho apesar da poda P1. A declaração do clamp dinâmico deve permanecer como limite da tradução,
sem anunciar exatidão de um comportamento de hardware ainda não verificado.

**(c) Draw — a lista cobre os blocos conceituais, mas Configure não é só geometria.**
(Verificado por leitura no nosso código.) Preservar FlushWork e FlushCaching antes de consultar o pipeline; testar
pipeline nulo antes de IsMeshPipeline e manter o caminho assíncrono/deferred existente. No Configure, conservar:

- atualização de uniform/storage/texture buffers e seus produtores/sincronização;
- resolução/atualização de alvos, seleção de framebuffer e RequestRenderpass;
- layout/atualização/binding de descritores, pipeline, push constants de rescaling/render area e barreiras;
- a validação de estado gráfico que já protege o draw, e os locks dos caches.
`DoUpdateGraphicsBuffers` mistura UpdateIndexBuffer/UpdateVertexBuffers/UpdateTransformFeedbackBuffers com as
atualizações de recursos de todos os estágios; não se pode pular a função inteira para economizar a parte de
geometria. Depois do draw, manter FlushStorageWrites (task/mesh também podem escrever storage), o ciclo das
queries e TickWork/saídas de escopo. Preservar a recusa nativa real e distinguir o adiamento assíncrono de falha.
Transform feedback, indireto, driver/extensão e limite de grupos continuam com as recusas do desenho; não emitir
acidentalmente o comando comum. Capturar grupos/estado necessários por valor na gravação para o worker, como no
caminho existente, sem ler depois um bool mutável do próximo draw.

- **[D] S15-D21 — P5 é suposição, não equivalência demonstrada.** O controle `first != 0` é útil para saber se o
  atalho da referência é exercido; se der não zero, não concluir que ignorá-lo é seguro. Alternativa: manter o
  suporte explicitamente limitado ou fechar a semântica de base antes de anunciar equivalência. O contador não
  corrige resultado e não é motivo para dispensar imagem/caso com first não zero. Não há ocorrência medida aqui.
- **[D] S15-D22 — escopo do custo e da medida.** “Custo zero além do teste de bit” no passo 8 só pode descrever o
  diagnóstico desligado, não o caminho mesh: os 80 bytes/comparação do passo 6 continuam mesmo sem estatísticas.
  P1/P3 reduzem trabalho emitido, mas isso não demonstra ganho/limite superior de tempo contra o driver do fork;
  medir como pede a rodada. P4 corretamente conserva o mapa expandido; contabilizar toda a memória compartilhada
  e os limites combinados com payload, não só o array de atributos. P6 protege os módulos antigos, mas não mede
  o teste de bit por draw no host; o FE é o controle desse custo no caminho comum.

**Rodou:** leitura do desenho, pipeline/Configure/buffer cache/IR e emissão da referência Fritchii
fritchii-v5.8.4 (`4f5c531`), incluindo targets, CopyLines e acessos ISBE; diff check. **Não rodou:** desenho sem
implementação: nenhum harness/mutação, SPIR-V, GPU, MSVC, jogo ou A/B. Não repeti os levantamentos relatados.
O bloqueante é requisito de interface, com contraexemplo deduzido do código; não é alegação de falha já medida no Ocarina.

### S15.46 Parecer do diff S15-D18 e B4 passo 4 sobre `b3acd9f` (revisor, 2026-11-12)

**Veredito: aprovado nesta etapa. [B] abertos: nenhum.** Peças `7713e3e`, `10f0c48`; relatos S15.42/43.

**Verificado por leitura:** RequireTokenRefusal inclui a mesma terceira mensagem que o seletor efetivo já usa;
não afrouxa a aceitação das outras classes. Comentários do registro e ambiente acompanham B5.
GotoPass com converge_exits cria um rótulo e Return no fim da raiz, constrói o corpo antes dele e transforma Exit
em Goto incondicional para esse alvo. Return de função mantém o ramo próprio. BuildASL só liga em Task/Mesh;
os outros estágios conservam o caminho anterior. O teste chega ao CFG/BuildASL reais e exige um Return em cada
estágio novo, dois em VertexB/Fragment. As duas mutações relatadas distinguem a opção desligada e ligada globalmente.
Isso protege a convergência do ASL, sem alegar validação da barreira/terminador no SPIR-V ainda não implementado.

**[D] novo:** nenhum. **Fora do diff:** nada. **Rodou:** só leitura e diff check. **Não rodou:** não repetidos
17 casos / 500 asserções, convergência 1 caso / 4 asserções, duas mutações por asserção e msvc-check sem achados
relatados no registro. Sem TranslateProgram completo, módulo SPIR-V final, GPU, MSVC ou jogo. Passos 5 a 8
continuam dependendo do fechamento do desenho S15.44; S15-B3/B4 não foram reabertos.


### S15.47 Rodada em `0edacc7`: B2b e B3 no Windows, na porta da cabana (planejador, 2026-11-12, noite)

Partidas em `docs/logs/2026-11-12-porta-0edacc7/`, Ocarina, cache de shaders fora do lugar (relato do usuário):
- `180438`, `base`, girando no próprio eixo;
- `180606`, `base`, parado na porta da cabana;
- `180931`, `noshader` (as duas mitigações desligadas), parado na porta.
Capturas da mesma porta: `anexo-porta-vibeden-0edacc7.jpg` (a nossa, `base`) e `anexo-porta-fritchii-v5.8.4.jpg` (a
referência).

**As mitigações agem (verificado no log):**
- B2b: 6 programas `lowered in the barrier no-op mode`.
- B3: 25 braços aceitos (`float arms accepted without an exclusion proof 25`).
- As 42 recusas gráficas de "native barrier cancellation mode" e as 29 de `Phi` não resolvido, que aparecem no
  `noshader`, somem no `base`.
- Draws sem pipeline: de 1.918/s (62 por quadro) para 627/s (23 por quadro). Os programas recuperados desenham.

**A imagem não mudou no essencial (captura do usuário).** Continua sem sombra. Contra a referência na mesma porta,
faltam:
- a porta de madeira;
- o jarro à esquerda;
- as folhagens nas paredes;
- o cesto à direita;
- o gorro do Link.
A luz sai alaranjada e estourada; a referência é mais escura, com oclusão de ambiente. Objeto ausente começa por draw
e shader (`AGENTS.md` 8), e o log aponta duas lacunas:

1. **Task e mesh (B4, passos 5 a 8).** São 43 recusas "Unsupported native graphics shader stage 3": o estágio 3 é
   `Maxwell::ShaderType::Tessellation`, o slot onde o jogo prende o programa de mesh (S15.37). Elas derrubam os 23
   draws por quadro que sobram sem pipeline. Tantos objetos ausentes de uma vez combinam com geometria desenhada por
   mesh (hipótese forte). A M0 não chegou a responder: a partida `NO_MESH` do Fritchii veio sem captura (`perf-ledger.md`
   2, "Noite de 2026-11-12"). **É a primeira peça da imagem.** O desenho fechado está em S15.48.
2. **Dois programas de compute que não viram pipeline, em todo quadro.** São 55 a 57 dispatches recusados por segundo
   (`Work outcomes`: ~2 por quadro). Os motivos são `CreateComputePipeline: SPIR-V Instruction is not implemented` e
   `Failed to track indirect branch is not implemented`; o segundo está no registro desde O0.14 (`ocarina-plan.md`) e
   nunca foi atacado. Um compute recusado em todo quadro pode explicar a luz estourada (exposição automática) ou a
   falta de sombra (hipóteses, sem prova). O log não dizia quais programas nem qual instrução. Desde `94b8728`, os
   emissores dizem o nome da função e o erro do compute diz o `unique_hash` e o hash da chave. **Achar os dois no dump**
   (os 118 `*_cs.ash` de `shaders.zip`) **é trabalho de nuvem**: vai ao codador em `docs/inbox/coder.md`.

**Custo das mitigações (medido, uma partida por braço, parado na porta).** Com draws por quadro comparáveis (1.724 no
`base` e 1.747 no `noshader`, 1,3% de diferença):
- `base`: 27,75 FPS, quadro de 36,0 ms, trás a 16,62 µs por draw;
- `noshader`: 30,85 FPS, quadro de 32,4 ms, trás a 14,33 µs por draw.
**As duas mitigações custam ~11% do quadro**, acima do orçamento de 5% por item, sem ganho visível ainda. Hipótese: os
programas recuperados usam o caminho de tabela em buffer e comparação de profundidade, que é mais caro por draw.
**Decisão (planejador):** o padrão continua `on` até o B4 entrar, porque a imagem vem antes da velocidade (`AGENTS.md`
1). Na rodada do B4, a captura da porta diz o que cada uma traz:
- se a sombra e os objetos aparecerem sem elas, viram `off`;
- se aparecerem só com elas, o custo vira item de desempenho, com perfil.
**O que derrubaria:** uma segunda partida de cada braço com outro resultado (o nível do dia varia ~3,5%).

**M0 respondida (usuário, 2026-11-12, noite; `anexo-porta-fritchii-v5.8.4-no-mesh.jpg` e o log
`anexo-fritchii-v5.8.4-no-mesh-porta.txt.gz`, com 28 linhas `Draw skipped (EDEN_NX2_NO_MESH)`; medido, uma captura por
braço).** Com os draws de mesh pulados, o Fritchii perde **a porta de madeira e as heras do arco**; o gorro do Link fica
duvidoso na captura. Ele **mantém a luz escura, a oclusão de ambiente, o cesto e o vaso de planta**, e o contador segue
em 45 FPS. **Consequência:**
- o mesh explica a porta e as heras, não a sombra nem a luz estourada;
- a sombra e a luz são a meta do usuário, e passam a ser o primeiro alvo;
- o suspeito mais forte delas são os dois computes recusados em todo quadro (item 2 acima; hipótese);
- a ordem do codador muda: os computes antes do B4 (`docs/inbox/coder.md`);
- o B4 continua necessário para a porta e as heras, e não pesa no quadro da referência.

### S15.48 B4, passos 5 a 8: desenho fechado (planejador, 2026-11-12, noite; fecha S15.44 com o parecer S15.45)

**É o que o codador lê.** O desenho de execução é S15.44 (P1 a P6, a ordem dos passos e os testes), com as decisões
abaixo no lugar do que elas contradizem. Nenhuma decisão traz mecanismo, dono, thread ou contrato que o revisor não viu.
Todas são as alternativas que o próprio parecer propôs, então vão ao codador sem delta.

- **S15-B5 (incorporado): o que P1 conserva.** A interface do mesh conserva:
  (a) as genéricas lidas pelo fragmento;
  (b) os builtins que a rasterização consome: posição, camada, viewport, tamanho de ponto e as primitivas e a contagem
  (a estrutura da emissão);
  (c) **os builtins que o fragmento lê, em particular `PrimitiveId`**, como saída por primitiva (`PerPrimitiveEXT`),
  como na referência `fritchii-v5.8.4` (`4f5c531`, `DefineMeshOutputs`).
  As outras linhas não genéricas do cabeçalho (`ClipDistance` sem emissão real, `CullDistance`, `CullPrimitiveEXT`,
  `ViewportMask`, `VprsTableIndex`) são **recusadas com motivo próprio** quando o programa as escreve e o caminho não
  as emite. Nunca são podadas como genérica morta.
  Testes: o fragmento lê `PrimitiveId` e nenhuma genérica; e a genérica 0. A mutação que tira `PrimitiveId` da regra
  derruba uma asserção.
- **S15-D19 (incorporada):** a poda omite só as variáveis e as cópias de saída. O layout canônico (índice, grupo de 32,
  stride, número original de linhas) não muda. A dependência do fragmento vem pelo `RuntimeInfo` do pipeline (a chave
  já tem o hash do fragmento); não nasce cache de módulo de mesh independente do consumidor. A máscara `PerPrimitiveEXT`
  do fragmento corresponde à interface conservada. Teste: poda de uma linha intermediária com outra linha viva depois
  dela.
- **S15-D20 (decidida: clamp da referência, declarado).** Endereço constante fora da região: **prende como a
  referência**, porque é o que faz a referência rodar o jogo e recusar pode perder draws que o console desenha
  (`AGENTS.md` 4.1: na dúvida, o rápido e compatível). É aproximação declarada, não exatidão de hardware. Leva um
  contador de tradução, "acessos traduzidos com clamp constante", na linha `[Mesh]`, sem afirmar que o ramo executou.
  O `EmitIsbeWriteMapU32` com **endereço 3 é a contagem de primitivas**, como na referência, e fica fora da regra
  genérica de limites. Limites e unidade são por operação: payload e atributos em word (vindo de byte); mapa U8 em
  byte. Testes: primeiro e último endereço válido, o primeiro fora (clamp e contador) e a forma do endereço 3, com o
  tamanho tirado de `MeshInfo`. **Isto substitui, no teste (d) de S15.44, só "um imediato fora da região recusa"** (passa a prender e contar); o resto de (d) fica: imediato dentro da região sem `OpUMin`, dinâmico com `OpUMin`. A mutação correspondente: tirar o clamp do imediato fora da região derruba uma asserção. **O que derrubaria:** imagem errada num jogo que o clamp explique; então vira recusa com
  opcode, região e endereço no log.
- **S15-D21 (incorporada):** P5 é suposição. O contador de `first != 0` fica, e o relato e o log dizem "não
  demonstrado". Se ele der diferente de zero num jogo, abre item.
- **S15-D22 (incorporada):** "custo zero" só descreve o diagnóstico desligado. A conta de memória compartilhada inclui
  o payload e os limites combinados. O FE é o controle do teste de bit por draw no caminho comum. A medida é a da
  rodada.
- **Draw (parecer S15.45 (c), incorporado como requisito):**
  - antes de consultar o pipeline, `FlushWork` e `FlushCaching`;
  - pipeline nulo testado antes de `IsMeshPipeline`, e o caminho assíncrono e diferido de sempre;
  - no `Configure`, nada do que não é geometria é pulado: buffers uniform, storage e texture com seus produtores,
    alvos e render pass, descritores, push constants, barreiras e locks. `DoUpdateGraphicsBuffers` não se pula
    inteiro;
  - depois do draw, `FlushStorageWrites`, queries e `TickWork`;
  - transform feedback, indireto e limite de grupos continuam recusados;
  - os grupos e o estado vão por valor ao worker.
- **Ordem:** passos 5 a 8 como em S15.44, cada um em commit próprio, com o `msvc-check` da entrega **e o
  `--all-lines` nos arquivos que usam um tipo mudado** (o que derrubou o build em `88a65d5`).
- **Windows (uma rodada só, pela decisão do usuário em `handoff-planner.md` 1):** Ocarina na porta e na cabana, com
  captura contra a referência: a porta, o jarro, as folhagens e o gorro aparecem; zero recusa do estágio 3; linha
  `[Mesh]`; FPS contra `180606`.

### S15.49 Relato: B4 passos 5 a 8, task e mesh do SPIR-V ao draw (codador, 2026-11-12; `a227302..b1c7b83`)

Sobre `ce1e784`, pelo fechamento S15.48 (S15.44 com S15-B5 e S15-D19 a D22). Quatro commits, um por passo. Porte próprio
do caminho nativo do Fritchii `fritchii-v5.8.4` (`4f5c531`), lido nesta sessão; nada do Fritchii foi executado.

- **Passo 5, `a227302`.** `MeshInfo` em `IR::Program`, preenchido por `SetMeshInfo` (`translate_program.cpp`, declarado
  no `.h` para o teste) a partir de `Environment::MeshRegisters()` e `MeshPrimitiveHeader()`; base NVN `0x110` (task) e
  `0x310` (mesh). Emissão em `emit_spirv_mesh.cpp` e `DefineMesh` (`spirv_emit_context.cpp`): `TaskEXT`/`MeshEXT`, SPIR-V
  1.4 ou mais (abaixo disso, recusa com a versão), payload em `TaskPayloadWorkgroupEXT`, regiões em memória de grupo,
  epílogos no `Return` único do passo 4, `PatchMeshInstructions` (o Sirit v1.0.5 não tem `OpSetMeshOutputsEXT` nem
  `OpEmitMeshTasksEXT`; o patch exige achar o marcador exatamente uma vez). P1 a P3 como S15.44; o fragmento depois do mesh
  declara `PerPrimitiveEXT` só nas genéricas que o mesh escreve por primitiva.
- **Passo 6, `829735a`.** `video_core/mesh_state.h` (`MeshState`, `Hash`, `ProgramHash`, `NeedsRefresh`). `RefreshStages`
  monta a cópia (registradores e, com a posição de geometria ligada, os 80 bytes do endereço dela) e a passa por valor ao
  ambiente, também em `GetGraphicsEnvironments`. O ambiente escolhe o estágio: posição do vértice é task com a posição de
  tesselação ligada, senão mesh; a de tesselação é mesh. O cache em disco grava registradores e cabeçalho dos ambientes de
  task/mesh e sobe para a versão 38.
- **Passo 7, `62098a2`.** Dispositivo, `vkCmdDrawMeshTasksEXT`, pipeline e draw (lista abaixo). Regras puras em
  `video_core/mesh_draw.h`.
- **Passo 8, `b1c7b83`.** `video_core/mesh_stats.h` e a linha `[Mesh]` por relatório (exemplo exato no teste
  `mesh_stats.cpp`), mais uma linha `[Mesh] task|mesh program` por programa novo com linhas escritas e declaradas (P1),
  memória de grupo e payload contra os limites (P4) e endereços presos.

**O draw de mesh (contrato 4, S15.48).** Faz, na ordem de hoje: `FlushWork`, `FlushCaching`, pipeline nulo e o caminho
assíncrono/diferido, `PrepareCounter`, locks, `Configure` (uniform, storage, texture com produtores; alvos e render pass;
descritores; push constants; barreiras), estados dinâmicos, `NotifySegment`, `HandleTransformFeedback` (no-op, porque
transform feedback já recusou), `CounterEnable`, gravação, `FlushStorageWrites` e `TickWork`. **Pula:**
`UpdateIndexBuffer`, `UpdateVertexBuffers` e `UpdateTransformFeedbackBuffers` dentro de `DoUpdateGraphicsBuffers` (o
resto da função roda) e `BindHostGeometryBuffers` inteiro (índice, quad, vértice, transform feedback, indireto), e
`TryNx2IndirectReset`. Os grupos (`MakeDrawParams(...).num_vertices`) vão por valor ao lambda gravado.

**Lacunas locais decididas (para o revisor conferir):**
1. **Recusas de S15-B5 na tradução** (`AddMeshLines`): bytes de system values A, cores, texturas de função fixa e o byte
   reservado; distâncias de clip; system values C; `PrimitiveId`, camada e viewport **por vértice** (no EXT só existem por
   primitiva); tamanho de ponto e posição **por primitiva**; uma genérica escrita por vértice e por primitiva (duas saídas
   na mesma location); limites de vértices ou primitivas zero; acesso a memória compartilhada num programa task/mesh (o
   tamanho dela não é conhecido sem QMD). Cada uma com mensagem própria. **Risco:** se um programa do Ocarina cair numa
   delas, a recusa aparece com o nome no log; a referência descartava em silêncio. Os dumps recusados (`.bin`) não trazem o
   SPH, então não deu para conferir na nuvem quais caem.
2. **Desvio da referência:** o prólogo da task zera a contagem de grupos de mesh (palavra 1 do payload) antes da barreira,
   para que uma task que não escreve contagem lance zero grupos (S15.37); na referência a memória fica indefinida.
3. **Slot de geometria como cabeçalho sem código** (hash 0 com mesh ligado), como a referência. Cabeçalho em endereço não
   mapeado: `RefreshStages` falha o draw com `LOG_ERROR`.
4. **`ProgramHash` inclui o estágio:** o mesmo código é task com a tesselação ligada e mesh sem ela, com o mesmo estado.
5. **Releitura do cabeçalho (S15-D16) dentro de `RefreshStages`**, no topo, antes do teste de `Dirty::Shaders`: é o mesmo
   ponto do draw que o desenho pede (antes de `RefreshStages`), no dono da cópia. O teste do bit vem primeiro.
6. **Sem a extensão e em driver AMD a recusa é do pipeline** (`NoteRefusal` com o motivo; nem se cria pipeline), e os
   draws contam como "sem pipeline" no `Work outcomes`. O AMD deixa a extensão desligada já na criação do dispositivo.
7. **Draws recusados** (indireto, transform feedback, grupos acima do limite) contam como `DrawConfigure` no `Work
   outcomes` (não criei evento novo) e por motivo no `[Mesh]`, com aviso limitado a 8.
8. **Draw instanciado de mesh** é lançado uma vez, como a referência, e contado no `[Mesh]` ("instanced (drawn once)"); não
   é recusa. Desenhar uma vez pode faltar geometria, se ocorrer.
9. **Pipeline:** estados dinâmicos de entrada de vértices, topologia, restart e pontos de controle saem da lista num
   pipeline de mesh (regra do Vulkan); o push constant range e os `PushConstants` ganham os bits de task e mesh.
10. **Linha de dispositivo:** `Task and mesh shaders: on|off (...)` com os limites, uma vez na criação.

**Harnesses (nuvem, sobre `b1c7b83`; o backend não mudou depois de `62098a2`):**
- `native-shader-harness/ir_suite.sh`: os dois casos novos de `SetMeshInfo` e os dois do B4 antigos: 4 casos, 50
  asserções.
- `native-mesh-harness/run.sh` (novo; Sirit v1.0.5, SPIRV-Headers do `main`): 7 casos, 2.088 asserções (1.925 antes do
  reforço de S15-D20 em `a3a52aa`); `spirv-val
  --target-env vulkan1.3`: 7 módulos válidos (mesh, task, poda, `PrimitiveId`, genérica por primitiva, fragmento com e sem
  `PerPrimitiveEXT`); **P6:** vértice, geometria e fragmento sem mesh idênticos palavra a palavra a `ce1e784`.
- `mesh-state-harness/run.sh` (novo): `-O2` e ASan+UBSan, ordem declarada e sementes 11 e 12: 7 casos, 68 asserções.
- **Mutações, todas por asserção, controle passando:** emissão 7 de 7 (sem poda; `PrimitiveId` fora da regra; clamp no
  imediato; imediato fora da região sem o clamp, pedido em `01865f6`; load para o índice do grupo; task terminando em `OpReturn`; fragmento sem `PerPrimitiveEXT`); tradução 3 de
  3, à mão (`PrimitiveId` por vértice aceito; clip aceito; texturas de função fixa aceitas); `mesh-state` 10 de 10
  (cabeçalho e `has_header` fora do hash; releitura só pela presença; estágio fora do `ProgramHash`; grupos sem recusa;
  limite da task para todo draw; memória compartilhada sem conferência; AMD aceito; relatório sem zerar; pipeline recusado
  contado como criado).
- `msvc-check`: passo 5, 17 arquivos, 0 achados, e `--all-lines` em 6 (5 verificados, `gl_shader_cache.cpp` não
  verificado: falta `glad`); passo 6, 7 arquivos e `--all-lines` em 4, 0 achados; passo 7, 16 arquivos (15 verificados,
  `vulkan_wrapper.cpp` não verificado: falta `vk_enum_string_helper.h`) e `--all-lines` em 7, 0 achados; passo 8, 8
  arquivos e `--all-lines` em 5, 0 achados.

**Não rodou e por quê:** os programas reais do zip não passaram pela tradução e emissão completas: os recusados são `.bin`
sem SPH e sem os registradores de mesh, e o `TranslateProgram` não roda no `ir_suite` (lê `Settings`). Os módulos do
harness são montados no IR. Nada de GPU, driver ou jogo.

**Não compila na nuvem** (primeira compilação real é o build do usuário): `vk_graphics_pipeline.cpp`,
`vk_pipeline_cache.cpp`, `vk_rasterizer.cpp`, `pipeline_helper.h`, `vulkan_device.cpp`, `vulkan_wrapper.cpp`,
`shader_cache.cpp`, `shader_environment.cpp`, `back_thread_stats.cpp`, os templates de `buffer_cache.h`,
`gl_shader_cache.cpp` (só o argumento padrão novo), e os `tests.exe` novos (`native_mesh.cpp`, `mesh_state.cpp`,
`mesh_draw.cpp`, `mesh_stats.cpp`).

**Só o Windows confirma:** o build; o driver aceitar os módulos e o pipeline de mesh; a imagem na porta e na cabana (porta,
jarro, folhagens, gorro); zero recusa "Unsupported native graphics shader stage 3"; as linhas `Task and mesh shaders: on`,
`[Mesh] ... program` e `[Mesh] pipelines`; a recusa nova de S15-B5 em algum programa real (lacuna 1); o cache antigo
descartado na versão 38; FPS contra `180606`; FE, Bananza e Pokopia com `[Mesh]` em zero.

**Custo esperado:** em todo draw de todo jogo, um teste do bit `MeshControl` no topo de `RefreshStages` e um `bool`
(`IsMeshPipeline`) no `PrepareDraw`; o FE é o controle. Num draw de mesh, a releitura de 80 bytes e a comparação, e
desenhar mais (a geometria que faltava). Medida: a rodada de S15.48.

### S15.50 Relato: os computes recusados em todo quadro (codador, 2026-11-12; `ab07f18..c9cc7f3`)

Pedido 1 de `docs/inbox/coder.md` (S15.47 item 2). Classe localizada; não mexeu em contrato.

**Como (sugestão do usuário):** o caso `[.native-shader-captured]` de `native_shader.cpp` passou a ler também os
`*_cs.ash` de `EDEN_NATIVE_SHADER_FIXTURES` (filtro opcional `EDEN_NATIVE_SHADER_CS`) e a passá-los pelo CFG, pelo
`TranslateProgram` e, com `EDEN_NATIVE_SPIRV_CHECK`, pelo `EmitSPIRV`, listando as falhas juntas (`7bf28ea`). Para isso o
`ir_suite.sh` liga o `common/settings.cpp` real e, com `NATIVE_IR_BACKEND_OBJ`, o backend e o Sirit (`ab07f18`). **Bônus:**
os dois casos que caíam em SIGSEGV por `Settings` ("actual shader frontend" e "reconvergence register names") passam: 2
casos, 104 asserções.

**O que o dump não traz** (por isso parte dos 118 não diz nada): constant buffers, tamanho de workgroup e de memória
compartilhada, o mapa de endereços nativo e as tabelas de BRX. O caso lê zero nos bancos, usa 32x1x1 e 48 KiB, e lança ao
ler além do código.

**Resultado nos 118 `*_cs.ash` do zip, um por vez, com o porte:** 59 passam até a emissão; 34 param no CFG lendo além do
código e 22 no CFG com "Token could not be found" (programas com desvio indireto, sem as tabelas: artefato do dump); 2
abortam numa asserção do Sirit em `DefineGlobalMemoryFunctions` (`0e75618569a14bc4`, `e70c1edef804b617`; já abortavam sem o
porte); 1 estoura 120 s (`a1f431d42ab2707c`).

**Achado 1, o "SPIR-V Instruction is not implemented":** `0400486024dec000_af644fe46c59ff88_cs.ash` para em
`EmitGlobalAtomicAddF32`: um `RED`/`ATOM` de float por endereço global cru. **Grau:** verificado na nuvem com o ambiente
substituto; que é **o** programa da partida só o log do Windows confirma (desde `94b8728` a linha traz o `unique_hash`). O
Fritchii v5.8.4 também recusa; o Eglantine `daily-20261112` (`c6d2acd`) e o lichii `build-160` resolvem pela mesma via dos
atômicos globais inteiros. **Porte próprio** (`c9cc7f3`): a função do atômico global ganha a variante `AddF32`, que acha o
storage buffer rastreado pelo endereço e faz um laço de compare-exchange sobre os bits da palavra; sem buffer, devolve zero,
como as outras. **Teste que falha sem o porte:** o caso estendido com o zip e `EDEN_NATIVE_SHADER_CS=af644fe46c59ff88` falha
na emissão sem `c9cc7f3` e passa com ele; o módulo passa no `spirv-val --target-env vulkan1.3 --scalar-block-layout` (sem
`--scalar-block-layout` o validador recusa o layout dos blocos de cbuf, que é o de sempre do backend).

**Achado 2, o "Failed to track indirect branch":** **não deu para identificar na nuvem.** Os 22 programas com "Token could
not be found" são candidatos, mas sem as tabelas de BRX todos falham igual. Falta: o `unique_hash` da linha de erro de uma
partida em `94b8728` ou depois, ou o dump `brx_stage` do programa. **Parei aqui**, como o pedido manda.

**Achado 3 (fora do pedido, preexistente):** os dois programas que abortam usam o tamanho do storage buffer NVN lido do
cbuf 0 com `uniform_types.U32` sem esse tipo definido. Num build Release a asserção do Sirit some e o módulo sairia com id 0
(SPIR-V inválido). Pode ser artefato dos bancos zerados; fica para o planejador decidir se vira item.

**Harnesses:** caso estendido nos 118 (acima) e no `af644fe46c59ff88` sozinho: 1 caso, 3 asserções; `native-mesh-harness`
de novo depois do porte: 7 casos, 2.088 asserções, 7 módulos válidos; `ir_suite` B4: 4 casos, 50 asserções.
`msvc-check` do porte: 6 arquivos, 0 achados. **Não compila na nuvem:** nada novo (o backend compila no harness).
**Só o Windows confirma:** a linha de erro do compute some no log e o `Work outcomes` perde ~1 recusa por quadro; o efeito
na imagem (sombra, exposição) é hipótese de S15.47. **Custo:** só nos programas com atômico de float global (um laço de
compare-exchange por acesso).

**Respostas ao pedido de `6fdbaf9` sobre o `GlobalAtomicAddF32`** (codador, 2026-11-12; lido no IR do programa traduzido
na nuvem com o ambiente substituto, bancos zerados):
1. **Por que o `GlobalMemoryToStorageBufferPass` não converteu:** o endereço não é um ponteiro de storage buffer lido de um
   cbuf. No IR, a palavra baixa é `(cbuf4[0x14] >> 16) * (cbuf4[0x1c] & 0xffff) << 16` mais `(cbuf4[0x14] & 0xffff) *
   (cbuf4[0x1c] & 0xffff)`, e a palavra alta é a constante `0x3F800000`. O passe rastreia o endereço até um par base e
   tamanho num cbuf (as posições NVN ou um ponteiro rastreado); aqui não há par a achar, com qualquer valor de cbuf, então
   consertar o passe não é o caminho para esta forma. **Grau:** verificado no IR da nuvem; a palavra alta constante pode
   ser efeito do dump (sem os registradores uniformes e os bancos reais), e só o log do Windows com a linha de erro nova
   mostra a forma da partida. O porte do caminho global fica.
2. **Quando nenhum buffer candidato contém o endereço:** a função percorre os storage buffers do programa (no nativo,
   escolhe a base mais próxima abaixo do endereço) e, sem nenhum, **não faz o atômico e devolve 0**, sem contador nem log.
   É falha silenciosa (`AGENTS.md` 5.1), a mesma que os atômicos inteiros, os loads e os stores globais já têm. **Com a
   forma acima, a palavra alta `0x3F800000` não cai em buffer nenhum**: se a partida mostrar essa forma, o pipeline passa a
   existir mas o atômico não tem efeito. **Teste que mostra isso:** não há; o executor de valor da nuvem
   (`hmma_spirv_interpreter.h`) não interpreta `DefineGlobalMemoryFunctions` (buffers, `OpPtrAccessChain` e o laço), então
   não dá para afirmar o valor devolvido por teste. Fica para o revisor e o planejador decidirem (contador de "atômico
   global sem buffer" atrás das estatísticas é o que cobriria o 5.1).
3. **Teste:** o programa que falhava emite e passa no `spirv-val` 1.3 com `--scalar-block-layout` (acima); caso de soma,
   não alcançado, pelo motivo do item 2.

### S15.51 Decisões sobre o relato S15.50 (planejador, 2026-11-12; sobre `a01faa0e`)

- **Porte do `GlobalAtomicAddF32` (`c9cc7f3`): segue para o revisor.** O caminho global fica, pelo motivo do item 1 de
  S15.50 (não há par base e tamanho a rastrear).
- **S15-I1, suspeita sobre a forma do endereço (aberto, prioridade alta, junto da rodada).** A palavra alta do endereço é a
  constante `0x3F800000`, que é o float 1,0. Endereço com metade alta igual a 1,0f é sinal de operando trocado (o valor
  usado como endereço) no lowering do `RED`/`ATOM` de float, ou no frontend, antes de ser sinal de memória real. Hipótese;
  pode ser efeito dos bancos zerados do dump. Antes do Windows: o codador confere na nuvem, nas palavras nativas do
  programa `af644fe46c59ff88`, quais registradores o `RED`/`ATOM` lê para endereço e valor, contra o NAK (`sm70.rs`) e o
  lowering do Eglantine. Se o operando estiver trocado, a correção é no lowering, e o porte de `c9cc7f3` pode até deixar
  de ser necessário para este programa. No Windows: a linha de erro nova (desde `94b8728`) diz a forma da partida.
- **S15-I2, atômico, load e store globais sem buffer candidato não fazem nada e devolvem 0, sem contador (aberto,
  prioridade média; preexistente, `AGENTS.md` 5.1).** Contar no lado da GPU pede escrita num buffer de diagnóstico; fica sem
  desenho até S15-I1 dizer se o caso acontece no jogo.
- **S15-I3, `uniform_types.U32` usado sem definição em `DefineGlobalMemoryFunctions` (aberto, prioridade alta;
  preexistente).** Em Release a asserção do Sirit some e o módulo sai com id 0: SPIR-V inválido, que pode derrubar o
  driver. Dois programas do zip (`0e75618569a14bc4`, `e70c1edef804b617`). Mesmo que os bancos zerados ajudem a provocar, o
  tipo usado tem de estar definido sempre que a função é emitida. Pedido localizado ao codador, com teste que aborta sem a
  correção.
- **S15-I4, um programa leva mais de 120 s na tradução (`a1f431d42ab2707c`) (aberto, prioridade média).** No jogo, isso
  seria travada longa ou pipeline que nunca chega. Medir onde o tempo vai (CFG, passes, emissão) antes de qualquer
  conserto; pode ser artefato do ambiente substituto (código lido além do fim).
- **"Failed to track indirect branch": parado** até haver o `unique_hash` de uma partida em `94b8728` ou depois, ou o dump
  `brx_stage` do programa.
- **Bônus registrado:** com o `settings.cpp` real ligado no `ir_suite`, os dois casos que caíam por `Settings::values`
  passam. A linha da tabela de `AGENTS.md` 6 sobre o `ir_suite` fica valendo; o SIGSEGV desses dois sumiu.

### S15.52 Parecer do diff B4 passos 5 a 8 sobre `7c84528` (revisor, 2026-11-12)

**Veredito:** bloqueado. [B] abertos: S15-B6. Peça: `a227302..b1c7b83` e `a3a52aa`, contra o fechamento S15.48. Volta
só o delta de S15-B6. O porte foi conferido contra o Fritchii `fritchii-v5.8.4` (`4f5c531`), clonado nesta revisão:
`emit_spirv_mesh.cpp`, `DefineMesh`, `AddMeshLines`, o bloco de task/mesh de `TranslateProgram`, `MeshStateHash`, a
escolha do estágio em `GraphicsEnvironment` e o draw. No caminho nativo, epílogos, layout das regiões (grupos de 32,
`mesh_primitive_base`, mapa com 4 bytes de cabeçalho), marcadores e `PatchMeshInstructions` são os da referência
(verificado por leitura lado a lado). As dez lacunas do relato S15.49 conferem com o código.

**Fidelidade a S15.48 (verificado por leitura):** S15-B5 (`PrimitiveId` conservado quando o fragmento lê; camada e
viewport sempre; o resto recusado em `AddMeshLines`); S15-D19 (a poda só invalida `MeshLineTarget::variable`; `FirstWord`
e `CopyLines` usam o número original de linhas; a dependência vem de `RuntimeInfo::mesh_consumer_loads`); S15-D20
(`RegionIndex` prende e conta; o endereço 3 de `EmitIsbeWriteMapU32` fica fora da regra); S15-D21 (texto "ignored, not
demonstrated"); a lista do draw (`FlushWork`, `FlushCaching`, pipeline nulo antes de `IsMeshPipeline`, `Configure` sem
pular recurso, `FlushStorageWrites`, `TickWork`, grupos por valor no lambda; `UpdateGraphicsBuffers` pula só índice,
vértice e transform feedback). Todo `switch` sem `default` sobre o estágio tem `Task` e `Mesh` (varredura abaixo).

- **[B] S15-B6: os limites combinados e o de saída não são conferidos, contra S15-D22 de S15.48** ("a conta de memória
  compartilhada inclui o payload e os limites combinados"). Evidência (verificado): `mesh_draw.h`, `Limits` e
  `CheckPipeline` têm só `maxTaskPayloadSize`, `maxTaskSharedMemorySize` e `maxMeshSharedMemorySize`;
  `vulkan_device.cpp` não lê `maxTaskPayloadAndSharedMemorySize`, `maxMeshPayloadAndSharedMemorySize`,
  `maxMeshOutputMemorySize` nem `maxMeshPayloadAndOutputMemorySize`; o payload de um programa de mesh não entra em
  conta nenhuma. Um pipeline acima de um desses limites vai ao driver como uso inválido, em vez de ser recusado com
  motivo (S15-D15). O layout canônico de P1 e o mapa de 4 bytes por byte de P4 fazem a memória de grupo crescer com o
  número de linhas, então o limite combinado é o primeiro a ser alcançado (hipótese sobre os programas reais; nenhum
  foi emitido). Fecha quando: `Limits` e `CheckPipeline` conferem os dois limites combinados de payload e memória de
  grupo e o de memória de saída (saídas declaradas depois da poda, pela regra de tamanho da extensão), cada um com
  motivo próprio, caso de teste no limite e um acima, e mutação; a linha `[Mesh] ... program` mostra os valores contra
  eles.
- **[D] S15-D23 (risco para a rodada única): recusas onde a referência conserva a linha e descarta a saída.**
  `AddMeshLines` recusa `PrimitiveId`, camada e viewport por vértice e tamanho de ponto e posição por primitiva. Na
  referência essas linhas ficam no layout e a saída é descartada, com o comentário "per-primitive values in vertex
  lines have no vertex output" (`spirv_emit_context.cpp`, `DefineMesh`), que sugere caso visto em jogo (hipótese). O
  dump não traz SPH, então ninguém sabe se os programas do Ocarina têm esses bits. Se tiverem, a porta e as heras
  continuam ausentes na rodada, com a recusa no log. A recusa veio da minha redação de S15-B5 e do fechamento; o que
  S15-B5 proibia era apagar **em silêncio**. Alternativa (`AGENTS.md` 4.1): para essas duas formas, conservar a linha,
  não declarar saída, escrever uma linha de aviso por programa com os bits e contar no `[Mesh] ... program`. A recusa
  continua para o que a referência também recusa (system values C) e para os bytes que ela nem lê (system values A,
  cores, texturas de função fixa), onde o layout seria desconhecido.
- **[D] S15-D24: nenhum programa real de mesh passou pela tradução e pela emissão.** O relato diz isso; desde `ab07f18`
  o `ir_suite` roda `TranslateProgram` com o `Settings` real e o backend. Alternativa barata antes do Windows: passar os
  `_rejected_at_` de estágio 3 do zip pelo lowering, por `TranslateProgram` como `Mesh` e por `EmitSPIRV`, com SPH e
  registradores sintéticos. Não prova layout, mas mostra recusa de instrução, o "Shared memory access" de `SetMeshInfo`
  e o marcador achado uma vez em código real.
- **[D] S15-D25: otimização da referência que não veio.** Lá a chave do pipeline de task e mesh ignora os atributos de
  vértice (`shader_cache.cpp`, `VertexAttributeMaskOf`: "Ocarina of Time: 191 keys for 31 sets of shaders, split only
  by the attribute registers", relato deles). Aqui a chave leva o estado de atributos, então o mesmo conjunto de
  programas compila várias vezes (custo de compilação e de draws pulados enquanto compila, não de quadro). Alternativa:
  ler `[Mesh] pipelines` contra o número de programas na rodada e portar a máscara se a razão for parecida.
- **[D] S15-D26: aproximações que só deixam rastro com as estatísticas ligadas.** O clamp constante (S15-D20), o draw
  instanciado lançado uma vez e o `first != 0` ignorado só aparecem atrás de `BackStats::Enabled()`. No perfil `play`
  nada os registra (`AGENTS.md` 4.1 pede a linha de log do relaxamento). Alternativa: uma linha de aviso na primeira
  ocorrência de cada um, fora das estatísticas; a do clamp é por programa, na criação do pipeline, e não custa por draw.
- **[D] S15-D27: cabeçalho de primitiva não mapeado escreve dois `LOG_ERROR` por draw, sem limite.**
  `ShaderCache::ReadMeshState` é chamado na releitura e de novo no refresh. Alternativa: limitar como os outros avisos
  do caminho nativo (os primeiros 8 e depois por potência de dois).
- **[D] S15-D28: estados dinâmicos depois de um pipeline de mesh (hipótese; portabilidade).** O pipeline de mesh não
  tem topologia, restart, pontos de controle nem entrada de vértices como dinâmicos (regra do Vulkan). Pelo texto da
  especificação, o que foi posto antes fica indefinido depois de ligar um pipeline sem o estado dinâmico, e o
  rastreador só repõe o que um registrador sujou. Na NVIDIA o estado persiste. Alternativa: sujar esses quatro estados
  quando o pipeline ligado deixa de ser de mesh.
- **[D] S15-D29: a contagem que a task entrega a `OpEmitMeshTasksEXT` não tem teto.** Vem da palavra 1 do payload em
  execução; acima de `maxMeshWorkGroupCount` ou de `maxMeshWorkGroupTotalCount` é comportamento indefinido no driver.
  A referência também não limita. Alternativa: `OpUMin` com o limite do dispositivo, declarado como o clamp de
  primitivas.
- **[D] S15-D30: duas suposições herdadas da referência, só para o relato dizer.** O módulo de mesh declara o payload
  de task mesmo sem task no pipeline; e um mesh na posição do vértice (sem task) usa a base NVN `0x310` da posição de
  tesselação. Iguais à referência (verificado); nenhuma demonstrada.

**Fora do diff:** nada crítico. **Rodou:** leitura do diff inteiro e da referência; varredura de todo `switch` sobre
`Shader::Stage` em `src` (25 no total; os 7 sem `default` têm `Task` e `Mesh`). Não repeti os harnesses: contagens do
relato S15.49 conferidas com a linha do `validation-log.md` (`ir_suite` 4 casos / 50 asserções; `native-mesh-harness`
7 casos / 2.088 asserções; `mesh-state-harness` 7 casos / 68 asserções; mutações 7, 3 e 10). **Não rodou:** nenhum
programa real, GPU, driver, MSVC nem jogo. Próximos ids: S15-B7 e S15-D31.

### S15.53 Parecer do lote mecânico `0edacc7` e `94b8728` sobre `7c84528` (revisor, 2026-11-12)

**Veredito:** aprovado. [B] abertos: nenhum.

- **`0edacc7`** (os seis `switch` com `Task` e `Mesh`): o comportamento antigo se mantém (verificado no diff): os
  quatro seguidos de `throw InvalidArgument` caem nele, e os construtores de contexto GLSL e GLASM lançam
  `NotImplementedException` no lugar de seguir com nome de estágio vazio (a entrada desses backends já recusa antes).
  Varredura de `src` em `7c84528`: 25 `switch` com `case` de `Stage`, 7 sem `default`, e os 7 têm `Task` e `Mesh`
  (verificado; os mapeamentos de `StageName`, `AddNVNStorageBuffers` e `CollectShaderInfoPass` mudaram depois, no
  passo 5 do B4, e entram no parecer S15.52).
- **`94b8728`** (texto de erro): os 76 `throw NotImplementedException("SPIR-V Instruction")` viraram
  `("SPIR-V Instruction {}", __func__)`, um a um, sem outro efeito (verificado: 76 linhas tiradas, 76 postas, nenhuma
  sem `__func__`); o construtor formata com `fmt::runtime` e acrescenta " is not implemented"; nada no código compara
  o texto antigo. O erro do pipeline de compute passa a levar `key.unique_hash` e `key.Hash()`, os nomes do dump.
- **[D] S15-D31:** a regra que `0edacc7` descobriu (o `msvc-check` só olha linhas mudadas, então um enumerador novo
  não acusa `switch` de outro arquivo) não está em `tools/msvc-check/README.md`. Alternativa: uma linha lá, com o
  `--all-lines` nos consumidores do tipo mudado, como S15.48 já pediu ao codador.

**Rodou:** leitura dos dois diffs; a varredura dos `switch` (script descartável, não commitado). Não repeti o
`msvc-check` do relato (8 arquivos, 0 achados, `validation-log.md`). **Não rodou:** MSVC; o texto novo num log real.

### S15.54 Parecer do diff dos computes recusados sobre `7c84528` (revisor, 2026-11-12)

**Veredito:** bloqueado. [B] abertos: S15-B7. Peça: `ab07f18..c9cc7f3`, relato S15.50, decisões S15.51. O ponto pedido
(S15-I1) levou ao bloqueante: a causa não está no lowering, está no teste novo.

- **[B] S15-B7: o caso estendido de `7bf28ea` traduz os dumps de compute fora de fase, e tudo o que S15.50 concluiu
  dele é artefato.** Evidência (verificado):
  1. `shader_environment.cpp`: num título nativo, `ComputeEnvironment` põe `initial_offset` e `start_address` em
     `sizeof(sph)` (`0x50`), e `DumpImpl` grava o código a partir de `initial_offset`. A primeira palavra do `.ash` é a
     do endereço `0x50`.
  2. `frontend/maxwell/location.h`: palavra de escalonamento é todo endereço múltiplo de `0x20`, em valor absoluto.
  3. O caso carrega o arquivo no endereço 0 e começa o CFG em 0. Resultado: uma instrução real em cada quatro é
     pulada como escalonamento, e as palavras de escalonamento (zeros nos índices 2, 6, 10 do arquivo) são decodificadas
     como instruções.
  4. No `af644fe46c59ff88`, as palavras dizem: `LD_C` de 64 bits em `0xd00` do arquivo (`cbuf0[0x30]` para o par
     R220:R221), `MOV` R250 e R251 em `0xe78` e `0xe80`, `RED` de float em `0xe88` com endereço R250:R251 e valor R0.
     O `LD_C` e o segundo `MOV` caem em índice múltiplo de 4 e somem na fase errada. R251 fica com o `MOV32I
     0x3f800000` de `0xe38`: **é daí a "palavra alta 1,0f" de S15-I1.**
  5. Sonda desta revisão (worktree descartável, nada commitado): dez palavras zero na frente e CFG em `0x50`. O IR do
     `af644fe46c59ff88` passa de 257 blocos e 1.734 linhas para 31 blocos e 1.027 linhas, com `GetCbufU32x2 #0` e
     **`StorageAtomicAddF32`**; não há `GlobalAtomicAddF32` nenhum.
  6. Os 118 `*_cs.ash`, um por processo, com emissão:

     | Braço | Passam | Falham no CFG | Abortam no Sirit | Estouram o tempo |
     | --- | --- | --- | --- | --- |
     | `7c84528`, fase do commit (repete S15.50) | 59 | 56 | 2 | 1 |
     | `7c84528`, fase certa | 114 | 0 | 4 | 0 |
     | `7bf28ea` (antes do porte), fase certa | 114 | 0 | 4 | 0 |

  Consequências, para o planejador marcar em S15.51: (a) **S15-I1 cai** (`retirado`): não há operando trocado no lowering; (b) **S15-I4 cai** (`retirado`): o programa
  `a1f431d42ab2707c` passa em menos de 2 s; (c) os 56 "sem tabelas de BRX" não existem; (d) o "teste que falha sem o
  porte" falha por um programa que o jogo não tem: na fase certa o `af644fe46c59ff88` emite **antes e depois** de
  `c9cc7f3` (`AGENTS.md` 5.3); (e) o programa que o Ocarina recusa com "SPIR-V Instruction is not implemented" **não
  está identificado**: nenhum dos 118 chega a um emissor não implementado com os bancos zerados.
  Fecha quando: o caso carrega o dump no endereço em que ele foi gravado e falha se a fase estiver errada (por
  exemplo, exige zero em toda posição de escalonamento do arquivo lido); o relato S15.50 é refeito sobre a rodada
  nova; e o porte `c9cc7f3` ganha evidência própria ou é dito como o que é: emissor de uma instrução que o frontend
  pode gerar, sem ocorrência demonstrada.
- **O porte `c9cc7f3` em si (verificado por leitura):** a variante `AddF32` de `DefineGlobalMemoryFunctions` repete o
  laço de compare-exchange do incremento inteiro, soma em float sobre os bits e devolve o valor antigo, como os
  atômicos inteiros. Não vi defeito nela. Fica presa só por S15-B7 (correção sem ocorrência verificada, `AGENTS.md` 1).
- **S15-I3 continua, com outra lista (verificado na fase certa, nos dois commits):** abortam
  `2d26fefebaf3b6d2`, `2fc477c1ee510edb`, `b55180d4c7cee40a` e `bbb043c34e2d2e47`, todos do Ocarina; os dois de S15.51
  (`0e75618569a14bc4`, `e70c1edef804b617`) passam. A pilha de um deles: `OpAccessChain` com tipo de id 0 dentro de
  `base_address` de `DefineGlobalMemoryFunctions`, ou seja `uniform_types.U32x2` (o `U32` da linha do tamanho é o
  vizinho). Em Release a asserção some e o módulo sai com id 0. Se depende dos bancos zerados, é hipótese.
- **[D] S15-D32: o pedido 1 de `inbox/coder.md` perdeu o objeto.** Ele manda conferir os registradores do `RED` contra
  o NAK por causa do `0x3F800000`. Alternativa: trocar pelo conserto do caso (S15-B7) e pela lista nova de S15-I3.
- **[D] S15-D33: o dump não basta para reproduzir o que depende do ambiente.** Faltam os valores de cbuf que a
  tradução leu, o endereço inicial, o workgroup e a memória compartilhada (S15.50 já lista). O ambiente guarda os
  valores lidos em `cbuf_values` para o cache em disco. Alternativa: `Dump` grava ao lado do `.ash` um arquivo pequeno
  com `start_address`, `initial_offset`, workgroup, memória compartilhada e `cbuf_values`; o caso passa a ler isso em
  vez de supor. Sem isso, o segundo compute ("Failed to track indirect branch") e o do emissor não implementado só se
  identificam pelo log de uma partida em `94b8728` ou depois, que já nomeia a função e o `unique_hash`.
- **Fora do diff:** o caso antigo de `native-graphics-shader-<N>.bin` não foi tocado pela fase (lê outro formato).

**Rodou:** decodificação das palavras do `af644fe46c59ff88` (script descartável); `ir_suite.sh` num worktree com a
sonda de fase, IR antes e depois; os 118 `*_cs.ash` com `EDEN_NATIVE_SPIRV_CHECK`, um por processo, nos três braços da
tabela (backend do `native-mesh-harness`, Sirit v1.0.5); `spirv-val --target-env vulkan1.3 --scalar-block-layout` nos
114 módulos da fase certa em `7c84528`: 114 válidos; `gdb` num dos quatro abortos. Parte mecânica por subagente (Sonnet,
esforço médio); conferi os IRs, as três somas e o `spirv-val` nos arquivos. **Não rodou:** GPU, MSVC, jogo. A repetição do braço do commit foi de propósito: era a suspeita (o relato não batia com as
palavras do programa). Próximos ids: S15-B8 e S15-D34.

### S15.52 Decisões sobre os pareceres de `8e5cd7c7` (B4 passos 5 a 8; computes) (planejador, 2026-11-12)

**Computes (S15-B7, aceito).** O caso estendido carregava o `.ash` no endereço 0, e o código foi gravado a partir de
`0x50` (`ComputeEnvironment`, `DumpImpl`). Fase errada: uma instrução em cada quatro virava escalonamento. O revisor
mostrou, na fase certa, 114 de 118 passando e o `af644fe46c59ff88` com `StorageAtomicAddF32` (S15.50 cai como
evidência). Consequências:
- **S15-I1 `retirado`:** o `0x3F800000` era o `MOV32I` que ficou em R251 na fase errada, não operando trocado.
- **S15-I4 `retirado`:** o programa passa em menos de 2 s na fase certa.
- **Porte `c9cc7f3`:** fica no código, dito como o que é: emissor de uma instrução que o frontend pode gerar, sem ocorrência
  demonstrada (o revisor não viu defeito nele). Não é mais "a correção do compute do Ocarina".
- **O compute de "SPIR-V Instruction is not implemented" e o de "Failed to track indirect branch" continuam sem nome:**
  só o log de uma partida em `94b8728` ou depois os identifica (a linha traz a função e o `unique_hash`).
- **S15-I3 continua com a lista nova:** `2d26fefebaf3b6d2`, `2fc477c1ee510edb`, `b55180d4c7cee40a`, `bbb043c34e2d2e47`.
- **S15-D32 incorporada:** o pedido 1 do codador passa a ser o conserto do caso (fase pelo endereço gravado, falha se a
  fase estiver errada) e a rodada refeita, mais o S15-I3. **S15-D33 (metadados do dump) incorporada como item
  localizado, depois:** `Dump` grava ao lado do `.ash` o endereço inicial, o deslocamento, o workgroup, a memória
  compartilhada e os `cbuf_values`, e o caso os lê. Sem isso a nuvem não reproduz o ambiente de um compute.

**B4 passos 5 a 8 (S15-B6, aceito; delta ao codador).** `Limits` e `CheckPipeline` passam a conferir
`maxTaskPayloadAndSharedMemorySize`, `maxMeshPayloadAndSharedMemorySize`, `maxMeshOutputMemorySize` e
`maxMeshPayloadAndOutputMemorySize` (saídas depois da poda), cada um com motivo próprio, caso no limite e um acima, e
mutação; a linha `[Mesh] ... program` mostra os valores contra eles. Deixas:
- **S15-D23 incorporada (`AGENTS.md` 4.1, o que faz rodar):** as linhas por primitiva em linha de vértice e as por
  vértice em linha de primitiva ficam no layout sem saída declarada, como a referência, com uma linha de aviso por
  programa (os bits) e contador em `[Mesh] ... program`, em vez de recusar o programa.
- **S15-D24 parada:** os programas de mesh do zip não trazem SPH; o caminho real é a rodada. Volta se S15-D33 passar a
  gravar o SPH.
- **S15-D25 parada até a rodada:** se `[Mesh] pipelines` contra o número de programas mostrar a mesma multiplicação da
  referência (191 chaves para 31 conjuntos), a máscara de atributos da chave (`VertexAttributeMaskOf`) entra como item.
- **S15-D26 incorporada:** linha de aviso na primeira ocorrência de cada aproximação (clamp constante por programa, na
  criação do pipeline; draw instanciado lançado uma vez; `first != 0`), fora das estatísticas.
- **S15-D27 incorporada:** o `LOG_ERROR` do cabeçalho de primitiva não mapeado vira aviso limitado (primeiras
  ocorrências e um contador), sem perder a contagem.
- **S15-D28 incorporada:** ao sair de um pipeline de mesh, sujar topologia, restart, pontos de controle e entrada de
  vértices. Custa um teste por troca de pipeline.
- **S15-D29 incorporada:** `OpUMin` da contagem da task com `maxMeshWorkGroupCount` do dispositivo, declarado como
  clamp no doc e no aviso de S15-D26.
- **S15-D30 incorporada no relato:** as duas suposições da referência ditas como tais.

### S15.55 Relato: deltas de S15-B7, S15-I3 e S15-B6, deixas do B4 (codador, 2026-11-12; `b6a8d57..14902c4`)

Pedido de `docs/inbox/coder.md` (decisões S15.52), itens 1 a 3; o item 4 (S15-D33) ficou para depois (abaixo). **Ordem da
entrega anterior:** o B4 (então pedido 2) veio antes dos computes (pedido 1), ao contrário da ordem pedida; desta vez a
ordem foi a do pedido.

**Procure antes de construir:** ampliei o caso `[.native-shader-captured]` (não há carregador novo) e o caso de emissão
`[native-spirv-emit]` de `native_mesh.cpp` (o mesmo binário do `native-mesh-harness`); o `DumpImpl`
(`shader_environment.cpp`) grava **só o código** de um compute, sem cbuf, endereço inicial, workgroup nem memória
compartilhada: por isso um "Failed to track indirect branch" não se reproduz na nuvem e não houve tentativa.

**1. S15-B7, o caso na fase certa (`b6a8d57`).** O `.ash` é carregado em `0x50` (o `initial_offset` de
`ComputeEnvironment`), o preenchimento de zeros do `DumpImpl` sai, e o mapa de endereços nativo do fim do arquivo passa a
servir os alvos de desvio (o atalho de identidade que eu tinha posto saiu). Palavra não zero numa posição de escalonamento
do programa (antes do mapa) acusa o programa como fora de fase, sem traduzir. **Mutação:** carregar em 0 acusa os dois
programas de teste (117 e 1.903 palavras fora do lugar). **S15.50 refeito sobre a fase certa** (zip inteiro, um programa
por processo, `EDEN_NATIVE_SPIRV_CHECK`, backend do `native-mesh-harness`), antes do item 2: **114 de 118 até a emissão,
4 abortam** (`2d26fefebaf3b6d2`, `2fc477c1ee510edb`, `b55180d4c7cee40a`, `bbb043c34e2d2e47`), nenhum falha no CFG e nenhum
estoura o tempo; os 114 módulos passam no `spirv-val` 1.3 com `--scalar-block-layout`. Bate com a tabela de S15.54. As
conclusões de S15.50 sobre o `af644fe46c59ff88`, os 56 "sem tabelas" e o tempo de 120 s caem (S15.52 já as retirou). **O
porte `c9cc7f3` (`GlobalAtomicAddF32` pelo caminho global) fica como emissor de uma instrução que o frontend pode gerar,
sem ocorrência demonstrada em programa do jogo;** o caso de emissão do item 2 o exercita (sem ele a emissão lança).

**2. S15-I3 (`770f6be`).** A causa: sem aliasing de descritores (`Profile::support_descriptor_aliasing`, falso no caso
de teste e em driver com `has_broken_descriptor_aliasing`), o módulo só declara a visão de 16 bytes do cbuf e a de 32 bits
dos storage buffers; `DefineGlobalMemoryFunctions` lia base e tamanho do descritor NVN pelas visões de 8 e 4 bytes do cbuf
e definia as funções globais de 64 e 128 bits sobre visões de storage inexistentes. Agora as palavras do descritor vêm da
visão que existe (componente do vetor de 16 bytes quando falta a de 4), e as funções largas leem e escrevem palavra a
palavra pela visão de 32 bits quando a larga falta; cbuf sem visão nenhuma lança com mensagem em vez de emitir id 0. **Com
aliasing (a placa do usuário), as instruções são as mesmas de antes, com a leitura do tamanho emitida depois da da base**
(ordem diferente, mesma semântica; os P6 não têm acesso global e não cobrem isso). **Teste:** caso novo de
`native_mesh.cpp` com um compute de atômico de float e store de 64 bits por endereço cru, nos dois perfis; aborta na
asserção do Sirit sem a correção e passa com ela (os dois módulos válidos). Os quatro programas do zip passam a emitir e
validar. **Grau:** que os quatro abortavam pelo perfil sem aliasing está verificado; na placa do usuário eles não
abortariam (hipótese de que esse não é um dos computes recusados no jogo).

**3. B4, delta de S15-B6 e as deixas (`0510abb`, `14902c4`).**
- **S15-B6:** `Limits` e `CheckPipeline` (`mesh_draw.h`) conferem `maxTaskPayloadAndSharedMemorySize`,
  `maxMeshPayloadAndSharedMemorySize` (o módulo de mesh declara o payload também), `maxMeshOutputMemorySize` e
  `maxMeshPayloadAndOutputMemorySize`, cada um com motivo próprio. A memória de saída segue a regra da extensão (Vulkan-Docs,
  "Mesh Shader Output", lida nesta sessão): `n_v·4·align(m_v, g_v) + n_p·4·align(m_p, g_p)`, com `n` = 4 × locations,
  índices de primitiva fora; as locations são as que a emissão declara depois da poda (contadas em `DefineMesh`).
  **Suposição:** built-in conta como uma location inteira (a regra não diz como built-ins escalares se agrupam; é limite
  superior, então pode recusar um programa no limite exato). O dispositivo lê e loga os quatro e as granularidades; a linha
  `[Mesh] ... program` mostra cada valor contra o limite. Casos no limite e um acima, por motivo; a granularidade (33
  vértices ocupam dois grupos). Mutações: os quatro limites e a granularidade.
- **S15-D23:** as linhas de `PrimitiveId`, camada e viewport por vértice e de tamanho de ponto e posição por primitiva
  ficam no layout sem saída, com `LOG_WARNING` por programa (os bits) e contagem em `MeshInfo::dropped_lines`, mostrada na
  linha `[Mesh] ... program`. Caso de tradução (a linha fica, a contagem é 1) e de emissão (camada por vértice e posição por
  primitiva sem saída; a genérica seguinte continua na linha 5). Mutação: contagem zerada cai por asserção.
- **S15-D26:** aviso fora das estatísticas no primeiro draw de mesh com `first != 0`, no primeiro instanciado, em cada
  programa com endereço constante preso (na criação do pipeline) e no primeiro pipeline de task (o teto de D29).
- **S15-D27:** o erro do cabeçalho não mapeado sai nas 8 primeiras vezes e depois em potências de dois, com a contagem.
- **S15-D28:** o primeiro pipeline comum depois de um de mesh repõe topologia, primitive restart e entrada de vértices
  (`StateTracker::InvalidatePrimitiveTopology` e as flags sujas). Pontos de controle não são estado dinâmico aqui.
- **S15-D29:** `OpUMin` da contagem lançada pela task com `maxMeshWorkGroupCount` (x), por `RuntimeInfo::mesh_max_task_launch`.
  Caso e mutação. O total (`maxMeshWorkGroupTotalCount`) não é lido: com y e z em 1, só vale se for menor que x (hipótese
  de que não é).
- **S15-D30 (suposições da referência):** o módulo de mesh declara o payload de task mesmo sem task no pipeline; e um mesh
  na posição do vértice (sem task) usa a base NVN `0x310` da posição de tesselação. Iguais ao Fritchii `4f5c531`; nenhuma
  demonstrada.

**Harnesses (sobre `14902c4`):** `ir_suite` com os casos de task/mesh e os dois que voltaram a rodar com o `Settings`: 6
casos, 165 asserções; `native-mesh-harness`: 10 casos, 3.888 asserções, 11 módulos válidos (`--scalar-block-layout`), P6
idêntico a `8679193`; `mesh-state-harness`: 8 casos, 77 asserções (`-O2`, ASan+UBSan, sementes 11 e 12). Mutações por
asserção: emissão 9 de 9, `mesh-state` 14 de 14, tradução 1 de 1 (S15-D23) e a da fase (acima); o caso de S15-I3 aborta
sem a correção (asserção do Sirit, não do Catch2). `msvc-check`: 17 arquivos, 0 achados; `--all-lines` em
`vk_pipeline_cache.cpp`, `vk_rasterizer.cpp`, `vulkan_device.cpp`, `vk_state_tracker.cpp`, `shader_cache.cpp`,
`vk_graphics_pipeline.cpp`, `vk_scheduler.cpp`: 7 de 7, 0 achados.

**Não compila na nuvem:** `vk_*`, `vulkan_device.cpp`, `shader_cache.cpp`. **Só o Windows confirma:** a linha do
dispositivo com os quatro limites; as linhas `[Mesh] ... program` (incluindo "kept without output"); os avisos de D26 e
D29; a imagem da porta e das heras; e os dois computes do jogo, que só o log de uma partida em `94b8728` ou depois nomeia.

**Item 4, S15-D33 (metadados do dump), não feito** nesta entrega.

### S15.56 Relato: Smell-D6, D7 e D12, S15-D33 e o lote de falhas silenciosas (codador, 2026-11-13; `471d97c..2171939`)

Pedido de `docs/inbox/coder.md` (S15.52 e `history/code-smells-2026-11-12.md` 6): os acréscimos do item 3 e os itens 4 e 5.
Um commit por efeito. **Procure antes de construir:** ampliei o caso `[.native-shader-captured]`, o `FormCounts` do
`buffer_texture.h`, os contadores de `storage_buffer_size.h` e os executores de mutação que já existiam
(`mesh-state-harness/mutants.py`, `index_program_mutants.py`, `buffer_texture_mutants.py`); o limitador de log de cada ponto
segue o vizinho (8 primeiras e potências de dois, como S15-D27); não existe limitador comum (há quatro funções parecidas,
`DiscardWatch::ShouldLog`, `ShouldLogNativeStorageClip` e outras), e unificá-las é parte de Smell-D4.

**Item 3, aproveitando a obra do B4.**
- **Smell-D7 (`471d97c`), defeito confirmado na leitura (verificado, `vk_rasterizer.cpp`, `MakeDrawParams`):** com `Quads`
  ou `QuadStrip` no registrador, o draw de mesh lançava 1,5 vez os grupos, e o primeiro vértice ia para um índice e deixava
  de ser contado como ignorado. `MeshDraw::LaunchOf` (`mesh_draw.h`, puro) lê contagem e primeiro dos registradores;
  topologia de quads num draw de mesh vira contador (`[Mesh] ... quad topology (groups as counted)`) e aviso na primeira
  vez. Se o jogo deixa quads no registrador num draw de mesh é hipótese: o contador responde. Caso novo e três mutações.
- **Smell-D6 (`d96119b`):** `PrepareDraw(is_indexed, indirect, instances, func)`; os membros saíram. Sem mudança de
  comportamento.

**Smell-D12 (`fff13a1`).** O caso dos dumps mudou, sem alterar texto, para `native_shader_captured.cpp`;
`EmptyEnvironment` foi para `native_shader_environment.h`, usado pelos dois arquivos. `ir_suite.sh` compila o arquivo que
`NATIVE_IR_TEST` nomeia (padrão: `native_shader.cpp`), ~12 s em vez de recompilar 16 mil linhas. Conferido: o texto movido
é igual ao de `faa65fb`; o zip inteiro dá **118 de 118 até a emissão, 118 módulos válidos** no `spirv-val` (vulkan1.3,
`--scalar-block-layout`; bate com 114 + os 4 de S15-I3); a mutação de fase (carregar em 0) derruba os 118.

**Item 4, S15-D33 (`f72d80e`, `e3743fb`).**
- `DumpImpl` grava `<id>_<hash>_<estágio>.env` ao lado do `.ash`: endereço inicial, deslocamento, memória local e
  compartilhada, workgroup, banco de texturas e cada palavra de cbuf que o emulador leu. Formato em
  `video_core/shader_dump_env.h` (puro, o mesmo para quem escreve e quem lê); arquivo cortado, campo faltando ou
  repetido e linha desconhecida são recusados, nunca lidos pela metade. Uma falha ao gravar o dump passa a sair no log.
- O caso usa o `.env` quando ele existe: carrega no deslocamento dele, começa o CFG no endereço inicial e **falha o
  programa numa leitura de cbuf que o emulador não fez**. Demonstrado na pasta de rascunho: com um `.env` sem leituras em
  todos os 118, 63 falham por "constant read the emulator did not make" (eles leem cbuf na tradução); `.env` cortado e
  deslocamento errado são acusados. Caso `[shader-dump-env]` (ida e volta, recusas) e cinco mutações, todas por asserção.
- **Achado (verificado, `vk_pipeline_cache.cpp`, `CreateComputePipeline`; `control_flow.cpp`):** o dump de compute vem
  logo depois do CFG, e é o CFG que lança "Failed to track indirect branch": **o compute que falha assim nunca chegou ao
  zip**, com ou sem metadados. `e3743fb` dumpa o programa no tratador da falha, com as leituras feitas até ela (o código já
  está inteiro em cache desde a construção do ambiente) e uma linha `dumped after its failure`. Gráficos ficam como
  estavam (o dump deles vem depois da tradução; uma falha antes não é dumpada). Sem teste na nuvem: `vk_pipeline_cache.cpp`
  não compila aqui; o Windows confirma.

**Item 5, lote de falhas silenciosas.**
- **Smell-D8 (`28c328f`):** `TuringMacroJitEnabled` foi para `macro_turing.h` e o `gpu_split.cpp` a chama. Sem mudança.
- **Smell-D21 (`7677af5`):** `EvaluateIndexProgram` não lê o cbuf quando falta operando (`Cbuf` e `CbufDynamic`). Caso
  ampliado, duas mutações.
- **Smell-D20 (`cc41157`):** os tetos da busca de exclusões contam quando agem, por teto (candidatos, lista cheia,
  caminhada, avaliação), em `FormCounts`, e a linha `[BufferTexture]` mostra os quatro. Modo novo no caso
  (40 comparações a mais: a exclusão real se perde e o teto é contado) e a lista cheia do modo 8. Duas mutações. Os tetos
  de caminhada e avaliação não têm caso que os alcance (o caso exige zero neles).
- **Smell-D3 (`f4484e2`):** `Graphics descriptor binding failed` sai nas 8 primeiras vezes e depois em potências de dois,
  com o total. A exceção fica (Smell-D10).
- **Smell-D2 (`dfaa437`):** binding nativo que termina nulo conta por motivo (sem endereço, sem trecho contíguo, faixa
  vazia), num total do processo mostrado na linha `Native storage bindings` ao lado dos cortes, com aviso nas 16 primeiras
  vezes por motivo e depois em potências de dois. Ponteiro zero continua sem contagem (é "sem buffer", não falha). Duas
  mutações.
- **Smell-D19 (`2171939`):** `BackStats::BeginSession` zera a janela do relatório; o `System` a chama junto da sessão do
  ListDiag, antes de existir qualquer produtor do jogo (`core.cpp`, comentário antes de `BeginSessionFromEnvironment`),
  então não há acesso concorrente. As contagens da última janela da partida anterior ainda caem na primeira janela da
  nova (a regra de alinhamento já descarta esse relatório). Sem teste na nuvem (`back_thread_stats.cpp` e `core.cpp` não
  ligam aqui).
- **Smell-D4, parado para o planejador.** Os 28 limitadores `static` de função não têm dono comum: zerá-los por sessão
  pede um tipo novo, usado por várias threads, em ~10 arquivos. Proposta, para decidir: um contador de geração de sessão
  incrementado em `BackStats::BeginSession` (mesmo ponto, sem produtores) e um `LogBudget` que guarda geração e contagem
  num atômico e recomeça quando a geração muda; os quatro limitadores parecidos viram esse um. Custo: uma leitura atômica
  a mais, só quando o erro acontece.

**Harnesses (sobre `2171939`):** `mesh-state-harness` 9 casos, 86 asserções (`-O2`, ASan+UBSan, sementes 11 e 12), 17 de 17
mutações; `native-mesh-harness` 10 casos, 3.888 asserções, 11 módulos válidos, P6 idêntico a `faa65fb` (rodado antes do
lote 5, que não toca o backend); `ir_suite`: casos padrão 14/752, `[buffer-texture-forms]`, `[buffer-texture-index]` e
`[buffer-texture-record]` 54/51.444, `[storage-ranges]` 10/801, `[shader-dump-env]` 1/11, captura do zip 118/118;
`storage-cache-harness` 11 casos, 237 asserções (`-O2` e ASan). Mutações por asserção: D21 2/2, D20 2/2, D2 2/2, D33 5/5,
fase 1/1. `msvc-check faa65fb`: 23 arquivos, 21 verificados, 0 achados; `--all-lines` em `vk_rasterizer.cpp` (em `d96119b`), 0 achados.

**Não compila na nuvem:** `vk_rasterizer.cpp`, `vk_pipeline_cache.cpp`, `shader_environment.cpp`, `back_thread_stats.cpp`,
`core.cpp` (`not checked` no `msvc-check`), `macro_turing_jit.h` (`not checked`), os templates de `buffer_cache.h`, `tests.exe`
com `native_shader_captured.cpp`. **Só o Windows confirma:** o build; com `dump_guest_shaders` ligado e o cache de shaders
fora do lugar, os `.env` ao lado dos `.ash` e os dois computes recusados no jogo na pasta de dump (linha `dumped after its
failure`), o que deixa a nuvem reproduzir o "Failed to track indirect branch"; a linha `[Mesh]` com `quad topology`.

### S15.57 Decisões sobre S15.55 e S15.56 (planejador, 2026-11-13)

- **Os dois relatos seguem para o revisor** (`inbox/reviewer.md`).
- **Smell-D4, aprovada a proposta do codador (localizada, prioridade baixa: diagnóstico):** contador de geração de sessão
  incrementado em `BackStats::BeginSession` e um `LogBudget` que guarda geração e contagem num atômico e recomeça quando a
  geração muda; os limitadores parecidos viram esse um. Entra no próximo lote do codador, depois da rodada.
- **O compute do "Failed to track indirect branch" nunca chegou ao zip** (o dump vinha depois do CFG); com `e3743fb` ele
  é dumpado no tratador da falha. A rodada do B4 (`windows-pending.md`) pede o dump ligado e o zip da pasta `dump`.
- **Teste do usuário em `8e5cd7c` (2026-11-13, sem log ainda):** plantas na cabana aparecem; porta e sombra não. Lido:
  o mesh desenha parte dos programas. A porta e as heras são do mesh (M0) e podiam estar na recusa que S15-D23 tirou
  (`0510abb`, depois de `8e5cd7c`); a sombra não depende do mesh (M0) e segue com os dois computes recusados. Hipóteses
  até o log.

### S15.58 Rodada do usuário em `c5ab548` e `8e5cd7c`: por que a porta e a sombra não vieram (planejador, 2026-11-13; zip `vibeden-logs-20261112-212933` e o dump da partida `212449`)

Partidas guardadas em `docs/logs/2026-11-13-b4-c5ab548/`; dump na chegada `2026-11-13-ocarina-c5ab548` de
`docs/dumps/shaders.zip` (dez `brx_stage4.txt` antigos, de antes de `5be8dd5`, saíram: os alvos novos têm o
deslocamento certo). Usuário: em `8e5cd7c` as plantas da cabana aparecem; em `c5ab548`, ainda sem porta nem sombra.

1. **Nenhum pipeline de mesh existe (verificado no log e no código).** A linha `[Mesh]` diz `pipelines: task 0, mesh 0`
   a partida toda, e há três `CreateGraphicsPipeline: Invalid stage 8` (8 é `Stage::Mesh`). A causa é `StageName`, em
   `backend/spirv/spirv_emit_context.cpp`: o esboço do passo 2 ("No mapping yet") lança para `Task` e `Mesh`. Todo
   programa real usa cbuf, e o nome da variável passa por `StageName`. O `native-mesh-harness` não pegou porque os
   programas dele são montados no IR, sem cbuf (o ponto cego de S15-D24). **A porta e as heras são do mesh (M0): não
   podiam aparecer.** Em 192,15 s o jogo para a execução ("Userspace PANIC", `svc_exception.cpp`) 70 ms depois das três
   falhas (192,08 s); a ligação é hipótese.
2. **Sete programas gráficos recusados por duas formas de `SHF` (verificado nas palavras):** 28 recusas de
   `SHF.R.U64` com o shift num registrador (`0x219`, `words[2] & ~0xff == 0x1200`, palavra baixa do funnel) e 26 de
   `USHF.R.U64` com imediato (`0x899`, `words[2] == 0x08001200 | alta`). São as duas formas do Fritchii `4f5c531` que
   S15.38 deixou de fora por falta do helper `right_shift_u64_low`. Daí vêm os 80 "Native graphics draw failed".
3. **Um compute falha em todo dispatch: `5161ff6650a3e7dd`, "Failed to track indirect branch"** (35 linhas, mais de mil
   dispatches pulados). Foi dumpado depois da falha (`e3743fb`), com `.env` (início `0x50`, workgroup 96, sem leituras de
   cbuf antes da falha). O de "SPIR-V Instruction is not implemented" não apareceu nesta partida. Pelo M0, a sombra não
   depende do mesh: este compute é o suspeito principal dela (hipótese).
4. **Um pipeline gráfico recusado pela tabela em buffer de 180.225 elementos com índice que varia dentro do draw**
   ("the record index is not the same for the whole draw is not implemented"; teto de 16.384 elementos). O S13c só
   resolve índice uniforme no draw.
5. **Menores:** 4 `assert texture format=0` em `format_lookup_table.cpp` (descritor de formato 0 amostrado); 3.661
   avisos "Storage buffer failed to track, using global memory fallbacks" numa partida, sem limite (custo de log na
   tradução).
6. **Velocidade (medido, uma partida por braço, cena não comparável à âncora):** cabana a ~26 FPS em `212930`; Bananza
   a 32 FPS na caverna em `212759`, sem recusa de shader.


### S15.59 Lote do codador de 2026-11-13: imagem primeiro, com desempenho e arquitetura em cada item (planejador; pedido do usuário)

Ordem do `AGENTS.md` 1: o que traz a imagem antes; depois o desempenho. **Em cada item:** o que muda, como encaixa na
arquitetura (contrato responsável, estrutura existente), o custo esperado e a medida, e o teste que falha sem a mudança.
Um commit por efeito; `msvc-check` da entrega; `code-index` em dia.

1. **Mesh: `StageName` para `Task` e `Mesh` (localizada; S15.58 item 1).** Os nomes que a referência usa (`ts`, `ms`). Varra
   o backend SPIR-V atrás de outros esboços do passo 2 que lancem para os dois estágios. **Teste:** o `native-mesh-harness`
   ganha um programa de mesh e um de task com leitura de cbuf e de storage buffer, e falha sem a correção. **Fecha
   S15-D24 em parte:** passe os programas de mesh reais do zip (chegada `2026-11-13-ocarina-c5ab548`, se o dump de gráfico
   os trouxer com `.env`) pela tradução e pela emissão no caso de dumps, com `spirv-val`; diga quantos e o que falha.
   **Custo:** nenhum fora do mesh (P6 de S15.44 continua: módulo de outro estágio igual palavra a palavra).
2. **`SHF.R.U64` da palavra baixa do funnel, nas formas `0x219` e `0x899` (porte da referência, caminho curto;
   S15.58 item 2).** O helper `right_shift_u64_low` e os dois ramos, como no Fritchii `4f5c531`. **Arquitetura,
   aproveitando a obra (Smell-D9 passos 1 e 2):** na família de shift, as codificações Maxwell que o helper e os ramos
   usam ganham nome (`constexpr`), e os registradores de rascunho (`250` a `252`) ganham nome e um verificador, só de
   teste, que acusa rascunho usado como operando da própria instrução. **Testes de valor** com as quatro palavras reais do
   log, shifts de 0 a 63, e os dois rascunhos coincidindo com um operando. **Custo:** 7 instruções Maxwell por `SHF` dessa
   forma, só nos programas que a usam.
3. **O compute `5161ff6650a3e7dd`, "Failed to track indirect branch" (investigação, depois porte; S15.58 item 3).**
   Reproduza na nuvem pelo caso de dumps (`.ash` e `.env` da chegada nova) e diga a forma do `BRX` que o rastreador do CFG
   não segue. Procure nos forks (ponta mais nova). **Arquitetura:** o rastreador de desvio indireto do CFG é caminho comum
   de todos os jogos; se o porte mudar a regra do rastreador (e não só acrescentar uma forma), pare e escreva um desenho
   curto. A rede é a de sempre: `native-lowering-diff`/`cfg_cmp` sobre o zip, "programa aceito não muda". **Custo:**
   nenhum por draw (é tradução).
4. **Tabela em buffer de 180.225 elementos com índice variável no draw (investigação e rascunho de desenho, classe
   contrato; S15.58 item 4).** Diga qual programa, que expressão é o índice, e o que a referência faz (Fritchii,
   `perf-ledger.md` 6 item 6, e o caminho de tabela grande dela). **Desempenho manda aqui:** o S13c mostrou que ligar
   a tabela inteira por draw custa milissegundos por draw (`native-shader-gaps.md` S13.23). O rascunho compara pelo menos
   duas formas pelo custo por draw e pela memória (por exemplo, a tabela ligada uma vez, com geração de escrita, contra
   a decodificação por draw), encaixa no contrato do S13c (cache das tabelas decodificadas) e diz a medida que decide.
   Sem código de produção antes do parecer.
5. **O `assert texture format=0` (investigação curta):** quem amostra o descritor de formato 0 (registro nulo de tabela
   em buffer, TIC fora de uso, outra coisa) e se a imagem perde algo; contador por origem em vez de só o assert.
6. **Smell-D4 pela sua proposta (S15.57), e o primeiro uso dele:** o aviso "Storage buffer failed to track" passa a ter
   orçamento por sessão e contador por programa. **Custo:** uma leitura atômica, só quando o aviso acontece.
7. **Desempenho, depois do parecer dos desenhos curtos de `perf-ledger.md` 9.2:** CQ4 (mapa de páginas na frente de
   `gpu_modified_ranges`), CQ3 (tabela de 1 elemento sem copiar nem comparar) e CQ5 (classe do método numa tabela). Os
   três são localizados; o revisor vê os desenhos enquanto os itens 1 a 6 andam.

**Para a próxima rodada (o usuário):** com os itens 1 e 2, a porta e as heras têm de aparecer (o mesh desenha) e os 80
draws falhados somem; o item 3 decide a sombra. O roteiro está em `windows-pending.md`.

### S15.60 Parecer dos deltas S15-B6/S15-B7 e do lote S15.56 sobre `e40bd75a` (revisor, 2026-11-13)

**Veredito:** B4 e computes **aprovados** no delta: S15-B6 e S15-B7 fechados; S15-I3 corrigido. Lote S15.56
**bloqueado somente no parser dos metadados**, por S15-B8. Peças: `b6a8d57..14902c4` e `471d97c..2171939`;
relatos S15.55/S15.56. Os demais efeitos independentes de S15.56 estão aprovados. A revisão não reabre S15.52 a S15.54.

**Conferido no código:** `MeshDraw::CheckPipeline` soma payload e memória compartilhada nos dois estágios e confere
os dois limites de saída; as locations contadas por `DefineMesh` são as declaradas após P1, e os limites/granularidades
vêm do dispositivo e aparecem no diagnóstico. S15-D23 preserva o índice da linha mesmo sem saída. O draw lê as
contagens cruas, e a saída de mesh repõe os estados dinâmicos na primeira pipeline comum. O clamp da task e os avisos
seguem as decisões de S15.52. A conta conservadora dos built-ins continua uma suposição declarada, não prova de imagem.

O caso capturado carrega em `0x50`, tira o padding e usa o mapa nativo de endereços; a guarda dos slots de scheduling
pega a fase errada. `DefineGlobalMemoryFunctions` usa as visões de cbuf/storage existentes; o teste de S15-I3 alcança o
emissor real nos dois perfis. As contagens 114 + 4 = 118 dos relatos e do registro batem. O porte de atômico float
continua suporte do emissor sem ocorrência demonstrada no jogo; S15-I1/I4 continuam retirados.

- **[B] S15-B8: o parser do `.env` aceita metadados conflitantes e ignora conteúdo desconhecido.** Evidência:
  `ShaderDumpEnv::Parse` (`shader_dump_env.h`, laço de `cbuf` e retorno em `end`) aceita duas entradas para o mesmo
  `(bank, offset)` com valores diferentes; `FixtureEnvironment::ReadCbufValue` escolhe a primeira silenciosamente.
  Também aceita `unknown 1` depois de `end`. Isso contradiz a recusa de campo repetido/linha desconhecida de S15.56
  e permite reproduzir com um valor escolhido por ordem do arquivo. **Sonda sobre o cabeçalho real:** controle válido
  aceito; `cbuf 1 16 7` seguido de `cbuf 1 16 99` aceito com ambos os valores; conteúdo desconhecido após `end` aceito
  (três entradas, três aceitas). **Fecha quando:** a leitura recusa chave de cbuf repetida e conteúdo após o terminador
  (pode permitir só espaço em branco), com erro identificável; ampliar `[shader-dump-env]` com ambos os casos e mutações
  que removam cada guarda. Volta só esse delta; não prende B4, S15-I3 nem os outros efeitos do lote.
- **[D] S15-D34: `.env` de compute bem-sucedido ainda pode estar incompleto.** `CreateComputePipeline` chama `env.Dump`
  depois do CFG, antes de `TranslateProgram`; leituras de cbuf feitas pela tradução não chegam ao arquivo se não houver
  exceção depois. A leitura estrita falha visivelmente, por isso não fabrica um verde, mas limita a reprodução prometida
  pelo comentário do formato. Alternativa: gravar/atualizar os metadados depois da tradução também; manter o dump no
  catch para a falha de CFG. O teste com `.env` vazio e 63 recusas relatado em S15.56 mostra por que isso importa, sem
  provar que os dumps do Windows já contêm todas as leituras.
- **[D] S15-D35: dois tetos de exclusões ainda sem caso que os alcance.** O relato declara a lacuna de caminhada e
  avaliação, e os casos só exigem zero nesses contadores. Alternativa: estender os mesmos casos quando essa área for
  tocada; o contador `list_full` mede quatro posições preenchidas, não demonstra uma quinta exclusão perdida.
- **Fora do diff:** nada novo bloqueante. A rodada S15.58 já identificou `StageName` e novas recusas; não é validação
  de imagem destes deltas nem motivo para repetir o corpus antigo nesta revisão.

**Rodou:** sonda C++20 `-O2` descartável contra `shader_dump_env.h`, três entradas acima. Procura prévia:
`code-index.md`, tabela de ferramentas e `[shader-dump-env]` existentes; reutilizado o parser real, sem harness novo.
**Não rodou:** suítes, mutações, sanitizers e `msvc-check` já relatados com contagens em S15.55/S15.56 e no
`validation-log.md`; não havia divergência que pedisse repetição. Sem build MSVC, driver nem jogo na nuvem; pendências
Windows continuam em `windows-pending.md`. Nenhum código de produção alterado. Próximos ids: S15-B9/D36.

### S15.61 Relato: lote S15.59, itens 1 a 6, e o delta de S15-B8 (codador, 2026-11-13; `030b118..1026d31`, e o patch do item 3)

Pedido de `docs/inbox/coder.md` (S15.59). **Ordem:** comecei pela ordem de S15.59 (1, 2, 3...). A ordem revista de S16.2.1
(o `SHF` só depois da reestruturação P1a; "nada novo entra no `switch` gigante") chegou ao `dev` enquanto eu trabalhava, e eu
só a li depois de empurrar o item 2 (`b3a2244`, `a95602c`). O porte está no `switch`; o planejador decide se ele fica (o P1a o
move junto com a família de shift, por movimento puro) ou se eu o reverto. O item 7 ficou de fora (desempenho espera shader,
caixa de `1f1ecda`). A ferramenta S16.1 não foi começada. O S15-B8 do parecer S15.60 está corrigido (abaixo).

**Procure antes de construir:** ampliei o caso `[native-spirv-emit]` (`native_mesh.cpp`), o `.env` de S15-D33, os casos de
shift do S15.38, o executor `s15_mutants.py`, os `mutants.py` de `native-mesh`, a rede `native-lowering-diff` (`hash.cpp`) e o
padrão de contagem de Smell-D2. O `LogBudget` é novo porque nenhum limitador existente sabe da sessão.

**1. `StageName` para task e mesh (`030b118`; verificado).**
- **A correção:** os nomes `ts` e `ms`, os da referência. Na varredura do backend, só `StageName` lançava; os outros `switch`
  de estágio têm `default` que não lança.
- **Teste:** um programa de task e um de mesh com leitura de cbuf e de storage buffer emitem e validam. Sem a correção, cai em
  "Invalid stage 7", o mesmo defeito do log. Mutação no executor do harness; P6 idêntico a `7564ed3`.
- **S15-D24, em parte (`f23deb3`):** a chegada `2026-11-13-ocarina-c5ab548` trouxe os três programas de mesh com o prefixo `uk`
  (o `StageToPrefix` não conhecia task e mesh). O `.env` deles não tinha estágio, nem o cabeçalho do programa (o `.ash` começa
  depois dele), nem os registradores e o cabeçalho de primitiva que a tradução de mesh lê. Resultado: **nenhum dos três** dá
  para traduzir na nuvem.
  - Agora os dumps usam `ts`/`ms`, e o `.env` ganha esses campos, opcionais (arquivos antigos continuam válidos); três mutações.
  - O carregador de `ms`/`ts` no caso dos dumps fica para quando chegar um dump com esses campos: sem dado, não há como testá-lo.
- **Custo:** nenhum fora do mesh.

**2. `SHF.R.U64`, palavra baixa do funil (`b3a2244`, `a95602c`; porte do Fritchii `4f5c531`).**
- **Smell-D9, passos 1 e 2, só na família de shift:** `MaxwellShift::*` com os nomes do `maxwell.inc`, e `ScratchA` a `ScratchC`
  para os registradores 250 a 252. As palavras baixadas dos 1.078 programas do zip (com e sem geometria) ficaram idênticas.
- **O porte:** `right_shift_u64_low`, sete instruções Maxwell que calculam `(low >> s) | (high << (32 - s)) | (high >> (s - 32))`
  (SHR e SHL dão 0 com deslocamento de 32 ou mais), mais os ramos `0x219` (shift em registrador) e `0x899` (`USHF` com imediato).
  - O helper escreve os rascunhos antes da última leitura dos operandos, e o destino por último.
  - Operando nativo na faixa dos rascunhos é recusado, com e sem spills (verificado: "native program uses lowering scratch
    registers" e "native register shadowing mode").
- **Testes de valor:**
  - as palavras do log (`032b7219…`, `09147219…`, `06087899…`, `0a137899…`), com shifts de 0 a 63 e o destino em cada operando;
  - um verificador só de teste (`ClobbersOperand`), que acusa leitura de operando já sobrescrito;
  - seis mutações (família `funnel-low-word` de `s15_mutants.py`), todas derrubadas por asserção.
- **Rede:** nenhum programa aceito antes mudou de palavras, e o de `0x219` passou a ser aceito. Os nove de `0x899` passam do
  shift e param em outro ponto: **`0x499` (oito) e `0x2bf` (um, `UPOPC`)**, os dois tratados no Fritchii `4f5c531`. Ou seja, o
  item 2 sozinho provavelmente não tira os 80 draws falhados; falta portar esses dois (hipótese até a rodada; decisão do
  planejador).
- **Custo:** sete instruções por `SHF` dessa forma, só nos programas que a usam.

**3. Compute `5161ff6650a3e7dd` (investigação; desenho curto; código só como patch).**
- **Reproduzido na nuvem** com o `.ash` e o `.env` da chegada nova: "cfg: Failed to track indirect branch", sem nenhuma leitura
  de cbuf antes. É forma, não dado.
- **Causa (verificado nas palavras do `.ash` e em `indirect_branch_table_track.cpp`):** o rastreador do CFG do Maxwell aceita só
  a sequência `IMNMX` → `SHL` → `LDC` → `BRX`. Nesse compute, antes do `BRX`, aparecem:
  1. `IMNMX R19, R41, 4`;
  2. **três `XMAD` e um `ISCADD`** (o `multiply_low` do nosso lowering para `IMAD R19, R19, 4, RZ`);
  3. `LDC R26, c[0x1][R19]` e `BRX R26`.
  O rastreador não reconhece a multiplicação e lança.
- **Referência:** o rastreador do Fritchii é idêntico ao nosso; a diferença está no lowering. O Fritchii `4f5c531` baixa `IMAD`
  por potência de dois, com somando zero, como **um `SHL`** ("also the form Eden's jump-table tracking expects").
- **Por que não está no `dev`:**
  - muda as palavras baixadas de **13 programas do Ocarina** no zip (nenhum de outro jogo; mesmo valor, aceitação igual), o que
    conta como mudar a geração de código de vários programas (`AGENTS.md` 2);
  - S16.2.1 segura forma nova no `switch` antes do P1a;
  - o `tempo` remoto guarda um braço de A/B de outra sessão, que não sobrescrevi.
  O commit pronto, com o teste, está em `docs/history/s15-61-imad-shl.patch` (aplicar com `git am`).
- **Desenho curto, para revisão:**
  - **(A, recomendada)** como a referência: no `case 0x824`, `IMAD Rd, Ra, 2^k, RZ` vira `SHL Rd, Ra, k`
    (`MaxwellShift::ShlImmediate`). Valor igual para todo operando, e uma instrução no lugar de quatro.
  - **(B)** o rastreador aceitar também `XMAD`×3 + `ISCADD` como multiplicação por constante. Não muda palavra de programa
    nenhum, mas muda a regra do rastreador, caminho comum de todos os jogos, e deixa uma forma só nossa, sem referência.
- **Teste do patch:**
  - o valor de `IMAD` por 2, 3, 4, 8, 16 e 2^31 (o 3 continua em `XMAD`);
  - as palavras reais do `5161ff…` em volta do `BRX`, com a multiplicação baixada pelo lowering novo, rastreadas pelo
    `TrackIndirectBranchTable` real (cinco entradas, cbuf 1). Falha sem a mudança.
- **O que a rodada confirma:** a linha do `5161ff…` some e, pelo M0, a sombra volta (hipótese).
- **Custo:** nenhum por draw; menos instruções nos 13 programas.

**4. Tabela em buffer de 180.225 elementos com índice variável (investigação; rascunho; sem código de produção).**
- **O que se sabe (verificado no log `212449`, 298 s):** uma combinação de programas do Ocarina foi recusada três vezes por uma
  tabela de 5.767.200 bytes (passo 32, campo 16, 180.225 elementos), acima do teto de 16.384, porque o índice do registro não é
  o mesmo no draw inteiro. É o mesmo buffer de materiais de S13.23, agora lido com índice que varia dentro do draw.
- **Qual programa e qual expressão de índice: não dá para dizer.** A linha de erro não nomeava os programas, e o tratador de falha
  dumpa todos os estágios misturados aos outros dumps. `9d0157f` acrescenta à linha o hash da chave e o `unique_hash` de cada
  programa; a próxima rodada com dump diz qual é.
- **Referência (lido em `texture_pass.cpp` da tag `fritchii-v5.8.4`, `MakeInst`):** quando o handle não dá para calcular por draw,
  o Fritchii **não** liga a tabela. Ele cai na busca antiga por um handle em cbuf ("at least gives the shader a texture"), uma
  aproximação sem prova de que a textura é a certa.
- **Formas, pelo custo:**
  - **(a) Tabela ligada uma vez por geração de escrita:** decodificar os 180.225 registros só quando o rastreador de memória
    disser que a faixa mudou (a ideia do CQ3, `perf-ledger.md` 9.2), e reaproveitar a faixa do descriptor buffer entre draws.
    Por draw, só o deslocamento; por mudança, a decodificação que custava ~7 ms (S13.23). Memória: uma cópia por tabela, não por
    pipeline (a de S13.23 chegou a 15 GB).
  - **(b) A aproximação da referência,** declarada (`AGENTS.md` 4.1) e com contador: barata, mas a textura pode sair errada.
  - **(c) Prova de faixa do índice** (um `IMNMX` ou outra expressão limitada) para ligar só `[min, max]`. Depende da expressão,
    que ainda não se sabe.
- **Encaixe:** (a) consome o cache de tabelas decodificadas do S13c (`CompactTextureTable`) com a chave de geração do CQ3, sem
  estrutura paralela.
- **Medida que decide:** com o programa nomeado, a expressão do índice decide se (c) cabe. Depois, no Ocarina: quantas vezes por
  segundo a tabela muda (o S13.24 viu 100% de bytes iguais) e o tempo por draw com (a).
- **Recomendação provisória:** (a), se a tabela quase não mudar; (b) como mitigação só se (a) passar do orçamento.

**5. `assert texture format=0` (`d8fda7a`).**
- **Quem lê o formato:** três chamadores leem o formato de um descritor: a imagem (`ImageInfo`), a vista (`PixelFormatFromTIC`) e
  a tradução de shader (`ConvertTexturePixelFormat`). O log não diz qual deles foi; pelo contexto (logo depois de linhas
  `[BufferTexture]`), parece ser a tradução (hipótese).
- **A mudança:** a função passa a receber a origem, e formato 0 é contado por origem e avisado nas 8 primeiras vezes de cada uma,
  depois em potências de dois, com o total. O formato lido continua `A8B8G8R8_UNORM`, e os outros formatos desconhecidos mantêm
  o assert. Teste e duas mutações.
- **Se a imagem perde algo, a rodada diz pela origem:** na tradução, muda só a suposição de formato do shader; numa imagem, os
  dados seriam lidos num formato inventado.

**6. Smell-D4 (`0e34cce`).**
- **O mecanismo:** `common/log_budget.h` tem uma geração de sessão, que sobe em `BackStats::BeginSession` antes de existir
  produtor, e o `LogBudget`, que guarda geração e contagem num atômico e loga as primeiras N ocorrências e depois as potências de
  dois.
- **Primeiro uso:** o "Storage buffer failed to track" passa de uma linha por acesso (3.661 numa partida) a uma por programa, com
  a contagem, sob orçamento por partida.
- **Teste:** três casos, em `-O2` e TSan, e três mutações. Os outros limitadores migram quando o código deles for tocado.
- **Custo:** uma leitura atômica e um compare-exchange, só quando o aviso acontece.

**Delta de S15-B8 (`1026d31`):** o parser do `.env` recusa a mesma palavra de cbuf dada duas vezes e qualquer conteúdo depois do
`end` (linhas em branco são aceitas), com erro que nomeia a linha. São dois casos novos em `[shader-dump-env]` e uma mutação por
guarda, as duas derrubadas.

**Medido sobre S15-D34 (para a decisão do planejador):** o caso dos dumps sobre o zip inteiro, agora com os `.env` reais da
chegada nova, dá **126 computes, 89 com `.env`, 55 falhas**:
- **54** por "constant read the emulator did not make": a tradução lê cbuf que o `.env` não tem, porque o dump de compute
  bem-sucedido vem antes de `TranslateProgram`;
- **1**, o `5161ff…`.
A leitura estrita acusa o furo em vez de inventar zero, como o parecer disse.

**Harnesses (sobre `1026d31`; o `native-mesh` sobre `030b118`, porque os outros itens não tocam o backend):**
- `native-mesh-harness`: 11 casos, 4.224 asserções, 13 módulos válidos, P6 idêntico a `7564ed3`; mutações 10 de 10.
- `ir_suite`:
  - `[native-funnel]`: 2 casos, 2.193 asserções;
  - `[shader-dump-env]`: 1 caso, 25 asserções;
  - `[texture-format-origin]`: 1 caso, 27 asserções;
  - `[storage-ranges]` e `[storage-write-extent]`: 12 casos, 866 asserções;
  - `[native-jump-table]` (só no patch): 1 caso, 52 asserções.
- `native-shader-harness/run.sh`: 4 casos, 104 asserções.
- `log_budget.cpp`: 3 casos, 26 asserções, em `-O2` e TSan.
- **Mutações por asserção:** `funnel-low-word` 6 de 6, campos opcionais do `.env` 3 de 3, S15-B8 2 de 2, formato 0 2 de 2,
  `LogBudget` 3 de 3.
- **Rede `hash.cpp`** sobre os 1.078 programas nativos do zip: com os nomes, palavras idênticas; o porte só acrescenta aceitos;
  o patch muda 13 programas.
- `msvc-check`: 0 achados em cada commit.

**Não compila na nuvem:** `shader_environment.cpp`, `vk_pipeline_cache.cpp`, `back_thread_stats.cpp`, `format_lookup_table.cpp`,
`image_info.cpp` e `util.cpp` (todos verificados pelo `msvc-check`), e o `tests.exe` com os casos novos.

**Só o Windows confirma:**
- `[Mesh] pipelines` acima de zero, sem `Invalid stage 8`, e a porta e as heras aparecendo;
- os draws falhados de `SHF` (devem sobrar os de `0x499`/`0x2bf`);
- as linhas novas: os programas da recusa de tabela, formato 0 por origem, e "Storage buffer failed to track" por programa;
- com o dump ligado, os `ms`/`ts` com o `.env` novo;
- com o patch do item 3 aplicado, a linha do `5161ff…` sumindo.

### S15.62 Parecer do diff S15.61, do delta de S15-B8 e do desenho curto do item 3 sobre `f4829d3` (revisor, 2026-11-13)

**Veredito:** aprovado. [B] abertos: nenhum. Peças: `030b118..1026d31` (itens 1, 2, 5 e 6 de S15.59 e o delta de
S15-B8), o desenho curto do item 3 (`history/s15-61-imad-shl.patch`) e o rascunho do item 4. S15-B8 fechado.

- **Delta de S15-B8 (`1026d31`): fechado.** Sonda descartável sobre o `shader_dump_env.h` real, seis entradas: controle
  aceito; a mesma palavra de cbuf duas vezes recusada com valor diferente e com valor igual ("constant buffer word read
  twice", com a linha); conteúdo depois de `end` recusado; só linhas em branco depois de `end` aceito; `stage` duas
  vezes recusado. Os campos opcionais novos (estágio, cabeçalho, estado de mesh) entram no máximo uma vez e com o
  número exato de palavras (verificado por leitura e pela sonda).
- **Item 1 (`030b118`, `f23deb3`):** `StageName` devolve `ts` e `ms`; `StageToPrefix` idem; `AddGraphicsDumpState` grava
  estágio, cabeçalho e, em task e mesh, os três registradores e o cabeçalho de primitiva (verificado). O carregador de
  `ms`/`ts` no caso dos dumps não existe ainda, como o relato diz: S15-D24 continua aberto nessa parte.
- **Item 2 (`b3a2244`, `a95602c`):** conferi `right_shift_u64_low` instrução a instrução: `(low >> s) | (high << (32 -
  s)) | (high >> (s - 32))`, com o zero do `SHR`/`SHL` do tradutor Maxwell para deslocamento de 32 ou mais (comparação
  sem sinal, então o negativo também). Dá certo para `s` de 0 a 63, inclusive 0 e 32 (verificado por leitura; os casos
  de valor são do codador). Os rascunhos A e B são escritos antes da última leitura de `low`, `high` e `shift`; a forma
  uniforme passa o imediato em C. Os nomes das codificações não mudam palavra nenhuma (rede relatada, não repetida).
- **Item 5 (`d8fda7a`):** o formato devolvido para o descritor de formato 0 é o mesmo de antes (o fim da função já
  devolvia `A8B8G8R8_UNORM` depois do assert); muda só o rastro, por origem (verificado).
- **Item 6 (`0e34cce`):** `LogBudget` guarda geração e contagem num atômico com compare-exchange; a geração sobe em
  `BackStats::BeginSession`, que `core.cpp` chama sempre, com ou sem estatísticas (verificado).
- **Item 3, desenho curto: forma A aprovada.** `IMAD Rd, Ra, 2^k, RZ` como `SHL Rd, Ra, k` dá o mesmo valor em 32 bits
  para qualquer operando, é a forma da referência e não toca o rastreador de desvio indireto, que é caminho de todos os
  jogos. A forma B deixaria no rastreador uma regra só nossa. O patch condiciona ao somando `RZ`, ao multiplicador
  potência de dois maior que 1 e à mesma máscara do ramo de multiplicação que já existe (verificado no patch). Os 13
  programas do Ocarina que mudam de palavras ficam declarados na entrega do commit.
- **[D] S15-D36: o item 3 é imagem e passa à frente da regra "nada novo no `switch`" de S16.2.1.** São sete linhas num
  `case` existente, e o item é o suspeito da sombra (`AGENTS.md` 1: imagem antes de estrutura). Alternativa: aplicar o
  patch agora, e o P1a o move junto com a família, por movimento puro. O mesmo vale para o `SHF` do item 2, que já
  entrou: reverter para reaplicar depois custa uma rodada e não muda o resultado.
- **[D] S15-D37: o item 2 sozinho não tira os 80 draws falhados** (relato: os nove programas de `0x899` param depois em
  `0x499` e `0x2bf`). Alternativa: portar os dois antes de pedir a rodada, ou a rodada sai sabendo que a contagem de
  draws falhados não é critério dela.
- **[D] S15-D38: deslocamento de 64 ou mais na forma de registrador dá 0.** O comentário do ramo de imediato diz que o
  hardware prende o U64 em 63; com registrador, o nosso resultado seria 0 e o do console `high >> 31` (hipótese; a
  referência faz igual). Alternativa: dizer no comentário que é suposição, e contar se um dia houver executor que veja.
- **[D] S15-D39: o limitador do formato 0 nasceu no molde antigo.** `null_texture_formats` é global do processo com o
  seu próprio "primeiros 8", um commit antes de o `LogBudget` existir; a segunda partida não ganha os avisos.
  Alternativa: trocar pelo `LogBudget` (um por origem) quando o arquivo for tocado, mantendo o total por origem.
- **[D] S15-D40: a linha "Storage buffer failed to track" não diz qual programa.** S15.59 pedia contador por programa;
  a linha traz a contagem do programa, mas não o identifica (o passe não tem o hash). Alternativa: o chamador que tem
  o `unique_hash` escreve a linha, ou o passe devolve a contagem em `Info` e o cache de pipelines a nomeia.
- **S15-D34, com a medida do relato (54 de 89 `.env` de compute sem as leituras da tradução):** deixa de ser hipótese.
  Enquanto o dump de compute bem-sucedido sair antes de `TranslateProgram`, mais da metade do corpus não reproduz na
  nuvem. Recomendo ao planejador ordenar a correção antes do próximo dump pedido ao usuário.
- **Rascunho do item 4 (tabela de 180.225 elementos com índice variável):** sem [B]; é rascunho sem a expressão do
  índice. A forma (a) é a que encaixa no contrato do S13c e na chave de geração do CQ3. A forma (b), se entrar, é
  mitigação de 4.1 e precisa das obrigações de lá (evidência, contador, como voltar). A medida "quantas vezes a tabela
  muda por segundo" decide, como o rascunho diz.
- **Fora do diff:** nada.

**Rodou:** leitura do diff inteiro e do patch; a sonda do parser acima (C++20, cabeçalho real, descartável). Procura
prévia: `[shader-dump-env]` e o parser existentes; nada novo criado. **Não rodou:** harnesses, mutações, rede `hash.cpp`
e `msvc-check` do relato (contagens conferidas com o `validation-log.md`; sem divergência que pedisse repetir); o
patch do item 3 não foi aplicado nem testado por mim; sem MSVC, driver nem jogo. Próximos ids: S15-B9 e S15-D41.

### S15.63 Decisões sobre o parecer S15.62 e o lote curto antes da rodada (planejador, 2026-11-13; sobre `5368ab51`)

**Regra que decide:** imagem e draws que falham vêm antes da estrutura (`AGENTS.md` 1). O P1a de S16 continua sendo o
passo seguinte, e move por movimento puro o que entrar agora no `switch`.

- **S15-D36 aceita.** O patch do item 3 (`history/s15-61-imad-shl.patch`, forma A aprovada em S15.62) entra já, antes do
  P1a: é o suspeito da sombra. O `SHF` do item 2 fica onde está, sem reverter.
- **S15-D37 aceita.** `0x499` (shift uniforme) e `0x2bf` (`UPOPC`) são portados do Fritchii `4f5c531` antes da rodada,
  pelo caminho curto de compatibilidade (`AGENTS.md` 2), no `switch` atual pelo mesmo motivo de D36. Sem eles, os nove
  programas de `0x899` continuam recusados e a rodada não diria se os draws falhados acabaram.
- **S15-D34 aceita, antes da rodada.** O `.env` de compute passa a ser gravado (ou completado) também depois de
  `TranslateProgram`, e o dump no `catch` da falha de CFG fica. Sem isso, 54 dos 89 `.env` de compute da próxima chegada
  continuariam sem as leituras da tradução (medida de S15.61).
- **S15-D38 aceita.** O comentário do ramo de registrador diz que o resultado 0 para deslocamento de 64 ou mais é
  suposição (a referência faz igual). Mecânica, no mesmo lote.
- **S15-D40 aceita.** O passe devolve a contagem em `Info` e quem tem o `unique_hash` escreve a linha. Entra por último no
  lote: sem ela, a próxima rodada traz de novo uma linha que não diz o programa.
- **S15-D39 aceita para quando o arquivo for tocado** (o limitador do formato 0 vira `LogBudget` por origem). Não abre
  item agora: o rastro por origem já basta para a rodada.
- **S15-D24 (carregador de `ms`/`ts` no caso dos dumps):** espera a primeira chegada com os campos novos.
- **Item 4 (tabela de 180.225 elementos):** espera o programa nomeado pela linha de `9d0157f` na rodada. A forma (a) é a
  candidata, como o rascunho e o parecer dizem.

**Lote do codador, nesta ordem (um commit por item, cada um com o seu teste):**
1. aplicar o patch do item 3 (`git am`), conferir que o teste dele ainda falha sem a mudança e declarar no commit os 13
   programas do Ocarina que mudam de palavras;
2. portar `0x499` e `0x2bf` (forma, teste de valor, rede `hash.cpp`: o que passa a ser aceito e onde os nove de `0x899`
   param agora);
3. S15-D34;
4. S15-D38 (comentário);
5. S15-D40.

Depois do lote, a rodada do B4 (`windows-pending.md`), e só então o P1a de S16. O CQ2 e o item 7 do S15.59 continuam atrás
dos itens de shader (caixa do codador).

### S15.64 Teste do usuário em `fc713ed`: o mesh desenha, mas com vértices jogados longe (feixes brancos), e a porta continua ausente (planejador, 2026-11-13; partida `223636`, `docs/logs/2026-11-13-feixes-fc713ed`)

**Partida:** Ocarina na cabana, `base`, cache de shaders **no lugar** (1.123 pipelines carregados do disco), sem dump. Duas
capturas da janela do jogo na pasta (`anexo-feixes-1.jpg`, `anexo-feixes-2.jpg`).

**O que o log mostra (verificado):**
- **O mesh roda:** 49 pipelines de task/mesh criados (`CreateGraphicsPipeline: [Mesh]`, programas de mesh `7acc35b0013df7e1`
  27 vezes, `bcee6794ad3e574d` 19, `b1ae21abb4d1a542` 2, `3e9552a33161ac4d` 1; task `81abcecd05b16242`), nenhum recusado,
  ~430 draws de mesh e ~2.000 grupos por segundo na cabana. Era zero em `c5ab548` (S15.58).
- **O compute `5161ff6650a3e7dd` roda:** nenhuma linha "Failed to track indirect branch"; dispatches 3.007/s, nenhum recusado.
- **Recusas que sobram:** só `0x499` (42) e `0x2bf` (2), as do item 2 de S15.63, que o codador está portando; 140 draws/s
  sem pipeline, 14.336 draws falhados até 189 s.
- O "Userspace PANIC" veio em 71,5 s (em `c5ab548`, 192 s).
- **Velocidade (uma partida, triagem):** 24,7 FPS na janela de 101 a 121 s, 1.652 draws por quadro, trás ocupada 31,5 ms por
  quadro, 19,1 µs por draw; ~26 FPS em `212930` (`c5ab548`), agora com os draws de mesh a mais.

**O que a imagem mostra (usuário e capturas):** a porta **não** aparece (o arco mostra o lado de fora; o usuário confirma que
a porta é fechada e não abre por dentro). Aparecem cunhas brancas opacas, de borda dura, que convergem num ponto e vão até a
borda da tela; numa das capturas o ponto é a cabeça do Link. **As cunhas piscam muito, quadro a quadro** (usuário,
2026-11-13): reforça vértice lido de memória não escrita, que muda a cada quadro, mais do que um índice errado e estável.

**Leitura (hipótese, a mais forte):** as cunhas são objetos de mesh desenhados com **parte dos vértices no lugar e parte
jogada longe** (posição não escrita, lida de outro vértice, ou com `w` zero, o que projeta para o infinito). Isso explica as
cunhas que partem de um ponto certo e a porta que, mesmo com draws de mesh, não aparece. O ponto na cabeça do Link sugere o
gorro, um dos objetos de mesh que faltavam (S15.47). Caem como explicação principal: raios de luz sem atenuação (a primeira
leitura, retirada) e o compute `5161ff` (não desenha geometria). O `SHF` não entra: os nove programas que ele destravou
continuam recusados em `0x499`.

**O que fazer (decisão):**
1. **Codador, item novo no topo do lote S15.63 (imagem):** achar por que vértices de mesh saem fora do lugar. Por onde
   começar, em ordem: (a) um vértice declarado em `SetMeshOutputs` que nenhuma lane escreve (contagem de vértices contra as
   escritas de posição; lanes que saem cedo pelo `converge_exits` ou pelo modo sem barreira); (b) o índice do vértice e do
   atributo tirado do deslocamento do `ISBEWR` (passo, base, posição contra atributo genérico); (c) os índices de primitiva
   (`IsbeWriteMapU8`/`U32`) apontando para vértices que não existem. Os programas `3e9552a33161ac4d` e `b1ae21abb4d1a542`
   já estão no zip (chegada `c5ab548`, sem o estado de mesh); comparar a emissão com a do Fritchii `4f5c531` para os mesmos
   programas, que desenha a porta. Teste: um programa de mesh montado que declara N vértices e escreve todos dá N posições
   válidas; a forma que falhar no programa real vira caso. Se a leitura apontar a causa sem o estado de mesh, segue; se
   precisar dele, para e espera o dump do passo 2.
2. **Usuário, uma partida curta neste mesmo build, quando puder:** cabana, **cache de shaders fora do lugar e
   `dump_guest_shaders` ligado** (o dump agora grava o estado de mesh, `f23deb3`). É o que deixa o codador traduzir na nuvem os
   programas `7acc35b0` e `bcee6794`, os mais usados. Se der, uma captura do Nsight no ponto das cunhas confirma qual draw as
   pinta (opcional).
3. A rodada do B4 (`windows-pending.md`) continua depois do lote; o critério "porta, heras, gorro" passa a depender deste item.

### S15.65 Relato: lote curto do S15.63 (codador, 2026-11-13; `fc713ed`, `1b8f10a`, `98438f9`, `e0e5184`, `746db98`)

Pedido de S15.63, itens 1 a 5, nesta ordem, um commit cada. O espinho branco do mesh (S15.64) está com outra sessão; nada
deste lote toca o mesh.

**1. Patch do item 3 (`fc713ed`; forma A aprovada em S15.62).** Aplicado com `git am`. O teste do patch falha com o lowering
anterior e passa com o novo. A rede `hash.cpp` sobre o zip inteiro dá os mesmos 13 programas do Ocarina com palavras novas,
todos ainda aceitos e com o mesmo valor; nenhum programa de outro jogo muda. A lista está no commit. O usuário testou esse
build (partida `223636`, S15.64). **Só o Windows confirma:** a linha do `5161ff…` sumir e a sombra voltar.

**2. `0x499` e `0x2bf` (`1b8f10a`; porte do Fritchii `4f5c531`).**
- **`0x499` (`USHF.L.U32.HI` com imediato na palavra alta):** o imediato deslocado para a esquerda por um registrador
  uniforme, como o `0x419` que já existe, com o `.W` no bit 39.
- **`0x2bf` (`UPOPC`):** `POPC` do registrador uniforme mapeado; o bit 63 inverte a entrada.
- Os dois entram na varredura de uniformes: destino, operandos estendidos e `uses_uniform_bank`.
- **Testes de valor** com as palavras em que os programas do zip paravam: deslocamentos de 0 a 69, com e sem `.W`; contagem
  de bits, também invertida. O executor de teste ganhou `BitCount32`. Cinco mutações (família `uniform-shift-popc`), todas
  derrubadas.
- **Rede:** nada aceito antes muda. **Dos 9 registros que paravam em `0x499`/`0x2bf`, 4 agora são aceitos inteiros. Os outros
  param em `0x292` (lógica uniforme, 2 programas), `0x202` (sombreamento de registrador, 2) e `0x887` (seleção uniforme, 1).**
  O Fritchii ainda não foi conferido para essas três; o S16.1 faz essa conta.
- **Custo:** uma ou duas instruções por forma, só nos programas que a usam.

**3. S15-D34 (`98438f9`).** No Vulkan e no OpenGL, o compute é dumpado de novo depois de `TranslateProgram`, e o `.env` sai
com as leituras de cbuf da tradução. O dump antes da tradução fica (preserva o programa se a tradução travar), e o do
tratador de falha também. Sem teste na nuvem: `vk_pipeline_cache.cpp` e `gl_shader_cache.cpp` não compilam aqui (o
`gl_shader_cache.cpp` sai `not checked` no `msvc-check` por causa do `glad`). **Só o Windows confirma:** com o dump da próxima
chegada, o caso de dumps não pode mais dar "constant read the emulator did not make" em compute que traduziu.

**4. S15-D38 (`e0e5184`).** Comentário no ramo de registrador: dar 0 para deslocamento de 64 ou mais é suposição. As palavras
baixadas do zip ficaram idênticas.

**5. S15-D40 (`746db98`).**
- **A mudança:** o passe de storage conta os acessos globais sem buffer rastreado em `Shader::Info::untracked_global_accesses`
  e não loga mais. Os caches de pipeline do Vulkan e do OpenGL, que têm o `unique_hash`, escrevem a linha por
  `NoteUntrackedGlobalAccesses` (`shader_cache.cpp`), sob o `LogBudget` por partida.
- **Teste:** 0, 1 e 3 acessos sem rastro ao lado de um rastreado; a mutação que tira a contagem derruba o caso.
- **Custo:** nenhum fora da tradução.

**Harnesses (sobre `746db98`):**
- `ir_suite`:
  - `[native-jump-table]`, `[native-funnel]` e `[native-uniform-shift-popc]`: 4 casos, 2.401 asserções;
  - `[storage-untracked]`, `[storage-ranges]` e `[storage-write-extent]`: 13 casos, 869 asserções.
- Mutações: `uniform-shift-popc` 5 de 5, contagem de D40 1 de 1.
- Rede `hash.cpp`: acréscimos e os 13 programas do item 1 só; D38 com palavras idênticas.
- `msvc-check`: 0 achados por commit. Não verificado: `gl_shader_cache.cpp` (falta o `glad`).

**Não compila na nuvem:** `vk_pipeline_cache.cpp`, `gl_shader_cache.cpp`, `shader_cache.cpp` (este verificado pelo
`msvc-check`).

**Só o Windows confirma:**
- os draws falhados de `SHF`/`0x499`/`0x2bf` descendo (sobram os dos 5 programas acima);
- o `5161ff…` e a sombra;
- a linha de storage com o programa;
- os `.env` de compute completos.

### S15.66 Partida com dump em `34b0d3c` (mesh com estado, tabela grande com os programas nomeados) e o FE em `fc713ed` (planejador, 2026-11-13; zip `vibeden-logs-20261112-224904`; `docs/logs/2026-11-13-mesh-dump-34b0d3c`)

**Partidas:** Ocarina `224839` em `34b0d3c` (o `dev` com o `0x499`/`0x2bf` de `1b8f10a`), `base`, cache de shaders fora do
lugar (zero pipeline carregado do disco), `dump_guest_shaders` ligado; FE `224210` em `fc713ed`, com a configuração por jogo
do FE (`Conservative`, `Uncompressed`), fora do perfil de medida. A `223636` do zip já está em S15.64.

**O que o log do Ocarina mostra (verificado):**
- Mesh: 340 a 370 draws de mesh por segundo, nenhum recusado. As cunhas continuam (usuário).
- Compute `5161ff6650a3e7dd`: nenhuma falha; dispatches sem recusa.
- **Recusas de forma que sobram, nos mesmos programas que paravam em `0x499`:** `0x292` (lógica uniforme, 21 linhas), `0x887`
  (seleção uniforme, 13) e `0x202` (sombreamento de registrador, 2), como o relato S15.65 previu na rede. Draws sem pipeline:
  63/s (eram 140/s em `fc713ed`).
- **A tabela de 180.225 elementos agora tem nome** (linha de `9d0157f`): pipelines `f84026cdbcc9c5f2` e `d48695856db54b91`,
  programas `0d90143f34a9716e` (vértice) e `30fc73a642a0053b` (fragmento), quatro recusas; e três "`[BufferTexture]` program
  refused" no mesmo instante. Os dois programas estão no dump, com `.env`.
- O "Userspace PANIC" segue em ~72 s.
- Velocidade: não comparável (cache fora do lugar e dump ligado: 16,5 FPS na janela de 146 a 166 s, com tradução no meio).

**FE `224210`:** abre e joga sem recusa nem falha de shader; 20,6 FPS na janela de 99 a 119 s, 3.426 draws por quadro, com a
espera das threads do jogo pelos locks dos caches em 33 ms por quadro (o conhecido de `perf-ledger.md` 3). Não é medida: a
configuração não é a do perfil.

**Dump:** chegada `2026-11-13-ocarina-34b0d3c` em `docs/dumps/shaders.zip` (1.297 arquivos novos). Traz os primeiros `ms` e
`ts` com o estado de mesh (dez programas de mesh, entre eles `7acc35b0013df7e1` e `bcee6794ad3e574d`, e as tasks
`81abcecd05b16242` e `24842837ce3a1a57`). Saíram 1.010 arquivos dos mesmos programas em versões antigas: `.env` sem os campos
de estágio e cabeçalho de `f23deb3` (outras amostras de cbuf) e `brx_stage4` baixados antes de `f23deb3` e das mudanças de
`IMAD` e `SHF`.

**Decisões:**
1. **Mesh (S15.64, com a outra sessão do codador):** o dump que faltava chegou; a investigação segue com `7acc35b0` e
   `bcee6794` traduzidos na nuvem.
2. **Item 4 de S15.59 sai da espera:** com `0d90143f34a9716e` e `30fc73a642a0053b`, dizer a expressão do índice e escolher entre
   as formas (a), (b) e (c) do rascunho de S15.61.
3. **As três formas novas (`0x292`, `0x887`, `0x202`) não viram mais um porte avulso:** é o que S16 quer parar. O codador faz a
   ferramenta S16.1 (a conta instrução a instrução contra o Fritchii sobre o zip inteiro, agora com esta chegada) e o porte sai
   da lista dela, por família, depois do P1a. Se a lista mostrar que só essas três faltam para estes programas, o planejador
   pode antecipá-las como em S15-D36.
4. A rodada do B4 espera o mesh: sem a porta, ela não teria o que mostrar.

### S15.67 Chegada de dump em `2a4a2cf` e a cunha do lado de fora (planejador, 2026-11-13; `docs/logs/2026-11-13-cunha-fora-2a4a2cf`)

**O que chegou:** o zip da pasta `dump` de uma partida do Ocarina em `2a4a2cf` (o `dev` com o lote curto inteiro, S15.65),
sem log; e uma captura da varanda da casa do Link, do lado de fora (`anexo-cunha-varanda.jpg`).

**Dump:** chegada `2026-11-13-ocarina-2a4a2cf` (750 arquivos novos). Treze programas de task e mesh, um novo
(`d8e1cf8a33a6afaf`, mesh). Os `.env` de compute agora trazem as leituras da tradução (S15-D34, `98438f9`), e por isso os 89
`.env` de compute antigos saíram, junto com 85 arquivos dos mesmos programas em versão antiga (`.env` com outras amostras de
cbuf, `brx_stage4` baixados antes de `1b8f10a`).

**Imagem (captura; hipótese até a comparação com a referência):**
- **A cunha é a mesma, agora do lado de fora:** branca, opaca, partindo da cabeça do Link até a borda da tela. Reforça o gorro
  como um dos objetos de mesh com vértices fora do lugar (S15.64).
- ~~Sombras parecem ter vindo~~ **(retirada no mesmo dia: o usuário confirma que não há sombra; as manchas da captura são
  textura e luz, não a sombra que falta).**

**Comparação na porta da cabana (usuário pediu; `anexo-porta-fritchii-v5.8.4.jpg` de `2026-11-12-porta-0edacc7` contra
`anexo-feixes-2.jpg` de `fc713ed`):**
- **Luz:** na referência o interior é escuro, iluminado só pelas lanternas e pela luz da porta; aqui ele sai claro e uniforme,
  como se o sol entrasse pelas paredes. É a sombra que falta: a sombra do sol (as paredes da casa tapam o sol), não uma
  sombra de objeto. Os dois computes que eram suspeitos rodam desde `fc713ed` e ela não veio: a causa é outra.
- **Objetos:** faltam a porta de madeira, as heras do arco, o cesto e o pano enrolado à direita, e o gorro comprido do Link;
  sobram as cunhas brancas, que partem da cabeça do Link.
- **Pista nova (verificado no log `224839`):** a linha `Back thread tables and ranges` conta **`aspect is not depth` 148/s**:
  amostras com comparação de profundidade (a forma de ler um mapa de sombra) caem num registro cuja view é de cor e, no
  padrão `buffer_table_depth_on_color=null`, amostram a view nula, que responde "iluminado". Em S13.49 o modo `bind` não mudou
  a imagem, mas os contadores estavam em zero naquela partida: o caminho não era exercido. Agora é. **Teste barato, sem
  recompilar:** a mesma porta com `vibeden.ps1 run -Profile bind` (o perfil já existe no exemplo) contra `base`, captura de
  cada uma; no log, `bound colour under depth compare` deve subir e `aspect is not depth` cair a zero. Se a sombra vier, o
  padrão da política volta à mesa (4.1: mitigação declarada, VUID 06479); se não vier, o próximo passo é captura do Nsight
  do passo de sombra.

### S15.68 Relato: a causa das cunhas do mesh (codador, 2026-11-13; `f3023d0`, `6f846c6`)

Pedido do usuário: achar o defeito de S15.64 e S15.67, que a outra sessão não tinha achado.

**Causa (verificada no IR dos programas do dump e no código; a imagem só o Windows confirma):**
- **Onde está:** os mesh `7acc35b0013df7e1` e `bcee6794ad3e574d` (chegada `2026-11-13-ocarina-2a4a2cf`) têm cada um 18
  sequências do funil de 64 bits baixadas por `right_shift_u64_low` (`a95602c`). A primeira é a palavra `032b7219` do log de
  `c5ab548`. Com essas sequências, os programas desempacotam os índices compactados dos triângulos de cada pedaço, com
  largura de bits variável.
- **O defeito:** o tradutor de `SHR` (`integer_shift_right.cpp`, herdado do yuzu) trata deslocamento de 32 ou mais como
  `resultado < 0 ? −1 : 0`, mas esse `resultado` é um `OpShiftRightLogical` de 32 ou mais, que o SPIR-V não define. A GPU
  NVIDIA usa `deslocamento & 31`. Assim, um deslocamento de `0xffffffe0` mantém o operando, e se ele é negativo sai −1.
- **Onde o funil quebra:** em `s = 0`, o termo `high >> (s − 32)` dá −1 sempre que a palavra alta tem o bit de cima ligado.
  O índice cujo campo começa numa fronteira de 32 bits sai `0xff` (a máscara) e aponta para um vértice que nenhuma lane
  escreveu. O epílogo publica 64 vértices lidos da memória de workgroup, que o Vulkan não zera, e o vértice não escrito traz o
  que o grupo anterior deixou. Isso explica a cunha até uma posição lixo, que muda a cada quadro, em todo objeto de mesh.
- **Por que só a partir desta semana:** antes de `a95602c` esses programas eram recusados (`SHF.R.U64`), e antes de `030b118`
  nenhum mesh desenhava. (Refinado em S15.71: o `a95602c` destrava exatamente esses dois meshes; outros meshes já desenhavam
  sem cunhas desde `030b118`.) O helper do Fritchii pressupõe o `SHR` corrigido da referência, que nós não tínhamos.
- **Retirado:** a hipótese de S15.64 sobre lanes que não escrevem os vértices. O fluxo do `7acc35b0` é linear até as escritas,
  e cada lane escreve os vértices `min(N−1, lane)` e `min(N−1, lane+32)`, no mesmo layout que o epílogo lê. A emissão (epílogo,
  acessos ao stage buffer) foi comparada com a do Fritchii `4f5c531` e equivale à nossa.

**Correção (`f3023d0`; porte do Fritchii `4f5c531` `integer_shift_right.cpp`):** sem `.W`, deslocamento de 32 ou mais dá 0, ou
`x >> 31` no `SHR.S32`. O valor não sai mais do deslocamento indefinido.
- **Teste:** a máquina escalar de teste ganhou um modo que desloca como o hardware (`& 31`), e os casos do funil rodam nos dois
  modos. Sem a correção, falham com `0xffffffff == 0`; com ela, passam.
- **Suíte do tradutor inteira, caso a caso, com e sem a correção (450 casos):** só os dois casos do funil mudam, de falha para
  sucesso. Os outros 448 dão o mesmo resultado, inclusive as três quebras antigas (dois `SIGSEGV`, um `abort`), iguais nos dois.
- **O que muda nos outros jogos:** qualquer `SHR` sem `.W` com deslocamento de 32 ou mais, operando negativo e
  `deslocamento & 31 == 0` dava −1 e agora dá 0. É a semântica do Maxwell e o que a referência faz. Se outro jogo dependia do −1,
  era de comportamento indefinido.

**Caso de dumps de task e mesh (`6f846c6`; S15-D24):** carrega `*_ms.ash`/`*_ts.ash` com o `.env` (estágio, cabeçalho, estado
de mesh), traduz e emite. `EDEN_NATIVE_IR_DUMP` grava o IR, que foi o que levou à causa. Na chegada `2a4a2cf`, os 13 programas
de task e mesh traduzem, emitem e passam no `spirv-val`.

**Só o Windows confirma:** as cunhas sumirem; a porta, as heras, o cesto e o gorro aparecerem. A sombra é outro defeito (S15.67)
e não muda com isto.

### S15.69 Frente da sombra: conversão X8_D24 ↔ A8B8G8R8 portada; o que a investigação descartou (subagente codador, conferido só pelo planejador; 2026-11-13)

**Autorização (usuário, 2026-11-13, madrugada):** o planejador abre subagentes codadores e revisa ele mesmo; outro revisor
confere depois. **Este código não passou pelo revisor: é [pendente de revisão] antes do `main`.**

**O que a investigação mostrou (relato do subagente, sobre o zip e uma sonda de tradução; conferido por amostra):**
- A sombra do sol é lida por ~60 programas de fragmento e 4 computes com um `TEX.DC` ligado direto (array 2D), pelo caminho
  normal de descritores, igual ao da referência. Não passa pela tabela em buffer.
- Os `aspect is not depth` a 148/s são outras texturas da tabela de 1.025 elementos das luzes locais: ruído, não a sombra
  (bate com o teste do `bind`, que não muda nada). **A pista de S15.67 fica retirada.**
- A tabela de 180.225 elementos não está no caminho da sombra (`30fc73a642a0053b` não tem comparação de profundidade).

**A diferença portada (Fritchii `4f5c531`):** a cópia entre uma imagem `X8_D24_UNORM` e uma de cor de 4 bytes que a apelida.
Aqui ela caía num `LOG_DEBUG "Unimplemented texture conversion"` e **não copiava nada** (falha em silêncio, 5.1); um mapa de
sombra que chega ao sampler por um apelido de cor ficaria com o conteúdo velho. Entram: `texture_cache/depth_color_conversion.h`
(seletor puro dos pares e a regra do apelido), os dois shaders de conversão, as duas funções no `blit_image`, o despacho em
`ConvertImage` e as views em `CopyImage`. O par sem conversor agora avisa uma vez por par, em `Warning`.

**Hipótese até a rodada:** que o mapa de sombra (ou o apelido dele) seja `X8_D24` e que essa cópia aconteça na cabana. O log
decide: qualquer linha `No texture conversion from … to …` nomeia o próximo par que falta.

**Rodou (subagente):** `[depth-color-conversion]` 3 casos, 25.103 asserções; 5 mutações de 5 derrubadas; `glslangValidator`
nos dois shaders; `msvc-check` 0 achados (`blit_image.cpp` não verificado por ele; sintaxe conferida à mão com cabeçalhos
substitutos). **Conferência do planejador:** leitura do diff inteiro contra o `blit_image.cpp`, `conversion.h` e os shaders
da referência; o seletor reproduz os pares antigos. **Não compila na nuvem:** `vk_texture_cache.cpp`, `blit_image.cpp`,
`texture_cache.h`, a geração dos SPIR-V.

**Se a sombra não vier:** captura do Nsight na porta da cabana, no draw de luz que amostra `TEX.DC` no array 2D (programa
como `5b1a1b108f91fed5`): formato, tamanho e camadas da imagem ligada, e o último draw ou cópia que a escreveu no quadro.


### S15.70 Relato: item 4 de S15.59, a tabela de 180.225 elementos (codador, 2026-11-13; `18e1f214`; classe localizada)

**A expressão do índice (verificado: `0d90143f34a9716e`/`30fc73a642a0053b` do zip, traduzidos na nuvem pelo caso de dumps
de task e mesh com os arquivos renomeados e, só para a sonda, `support_buffer_texture_handles` ligado e o teto subido; nada
disso commitado).** O vértice não tem tabela. O fragmento tem; o handle é `Select(VoteAny(true), a, b)`, `a` e `b` lidos da
mesma tabela (passo 32, campo 16). A regra "seleção de dois handles do mesmo array" do `Tracker` (`FindRaw`) roda antes da
regra do invólucro `VoteAny(true)` e faz o índice
`Select(VoteAny(true), idx(c4[136]), idx(c4[132]))`, com `idx(w) = (w & 0xC0000000) != 0x80000000 ? 0 : (w & 0xFFFFF) + c5[748]`.
Só palavras de cbuf; o único nó "por lane" é o `VoteAny(true)`, e o `UniformExpression` recusava operação de lane: virou
tabela, acima do teto de 16.384, e o pipeline foi recusado. Não é registro escrito pela GPU, nem atributo, nem `IMNMX`.

**Referência (`fritchii-v5.8.4`, `texture_pass.cpp`, `BuildHandleProgram`):** `VoteAny` e `VoteAll` são transparentes ("of a
condition on per-draw words only"), então o programa de handle por draw sai e a busca antiga em cbuf de `MakeInst` (o "at
least gives the shader a texture") não é o caminho deste programa (hipótese por leitura; o Fritchii não rodou aqui).

**O que entrou (forma (c), exata; não é mitigação):** `VoteAny(c)` e `VoteAll(c)` de um `c` uniforme valem `c` em toda lane
que as executa. `UniformExpression` aceita as duas sobre argumento uniforme; `BuildIndexProgram` as emite como o argumento
(nenhuma operação nova no programa de índice). O uso vira descritor de um elemento resolvido por draw (S13c). Por draw: a
avaliação do programa de índice, O(nós), como nos outros 170 programas de registro único; nada de tabela, nada de memória por
pipeline. A forma (a) não é necessária para este programa e não foi feita.

**Efeito no zip (847 programas de vértice e fragmento com `.env` de estágio):** só o `30fc73a6` muda. Os 243 descritores de
tabela em buffer dos que traduzem são iguais antes e depois (todos de um elemento), e a lista de falhas muda só na linha dele:
antes, a recusa do teto; depois, "constant read the emulator did not make: bank 2 offset 32", porque o `.env` só tem as
leituras que o emulador fez antes de recusar. Com as leituras ausentes valendo zero (sonda), ele traduz com três descritores
de um elemento (campos 16, 24 e 16).

**Testes:** "A select of two handles under a vote of a uniform condition has a uniform record index" (o formato do
`30fc73a6` pelo `Tracker`: `VoteAny(true)`, `VoteAll` de condição uniforme, e `VoteAny` de predicado por lane, que continua
tabela; o programa de índice dá o primeiro índice) e a expressão "votes of uniform conditions pick a word" na lista do caso
de três vias. Mutações: tirar os votos do `UniformExpression` derruba os dois casos (modos 0 e 1 e a expressão); tirar só
do `BuildIndexProgram`, idem. `ir_suite.sh` com as tags `[buffer-texture-*]`: 57 casos, 59.843 asserções; `[native-shader]`
inteiro: 434 casos passam, fora dois que alcançam código não ligado no harness (`GenericEnvironment` e a emissão SPIR-V:
SIGSEGV e SPIR-V vazio). `msvc-check` sobre `b326ab7a`: 2 arquivos, 0 achados.

**Só o Windows confirma:** a recusa do `f84026cd`/`d48695856` some do log; a textura desses draws é a certa (o índice
avaliado com as palavras reais do draw cai dentro da tabela; se não cair, o caminho de registro único já conta e loga).

### S15.71 Bissecção das cunhas: `a95602c` destrava os dois meshes principais (codador, 2026-11-13; teste do usuário em `b3a2244` e `a95602c`; `docs/logs/2026-11-13-bisseccao-a95602c`)

**O que o usuário viu.** As duas capturas são da mesma cena da cabana, no mesmo ângulo:

- **`b3a2244`** (`anexo-cabana-b3a2244.jpg`): sem cunhas. Aparecem os vasos, as plantas penduradas, o gorro e o resto.
- **`a95602c`** (`anexo-cabana-a95602c.jpg`): duas cunhas brancas atravessam a tela à altura do Link; o resto é igual.
- A porta de madeira não aparece em nenhum dos dois, como em nenhum commit até hoje.
- O gorro não é mesh e sempre apareceu (usuário). Por isso S15.64 a S15.68 erram quando usam o gorro como objeto de
  mesh. As cunhas partem perto do Link, mas o objeto delas não está identificado.

**O que o `a95602c` muda (verificado).** O lowering do `b3a2244` e o do `a95602c` rodaram sobre os 1.420 nativos do
Ocarina no zip (`docs/dumps/shaders.zip`). Só dois passam de recusado a traduzido, e são os dois meshes mais desenhados:

- o nativo `115bebfd00`, antes recusado em `0x800` (`SHF.R.U64` em registrador), vira o mesh `bcee6794ad3e574d`;
- o nativo `115c189200`, antes recusado em `0x8e0`, vira o mesh `7acc35b0013df7e1`.

A correspondência foi feita pelas palavras: as 683 e as 706 palavras do lowering atual estão todas no `.ash` do mesh
correspondente. As cunhas vêm desses dois programas.

**O código deles bate com o Fritchii `4f5c531` (verificado por decodificação, instrução por instrução).**

- **Os dois meshes:** as diferenças de lowering são todas de forma:
  - `LOP` no lugar de `LOP3` (LUT `0xc0`, `0xe2`, `0x3c` e `0x30` conferidas contra a nossa sequência);
  - a ordem das somas do `IADD`;
  - `R251` no lugar de `R250` como temporário;
  - os alvos de desvio, que mudam com o tamanho do código.
  - Os dois baixam no modo de tokens, sem recorrer ao modo sem barreira.
- **O task que os alimenta:** o nativo `115b4b3c00` vira o task `81abcecd05b16242`, com os mesmos registradores de mesh
  (`0xfc404`).
  - Ele só baixa no modo sem barreira: `barrier_noop_fallback`, 39 barreiras descartadas, recusa do modo de tokens
    `native barrier cancellation mode` em `0x17d0`.
  - O Fritchii também descarta essas barreiras: não há diferença nos `BSSY`/`BSYNC`.
  - As outras diferenças são de forma:
    - nós salvamos e restauramos o banco de predicados uniformes inteiro, onde a referência troca só o predicado usado;
    - `SHF` com `RZ` no lugar de `SHR`; com o limite de 32 do `SHF` do tradutor, o valor é o mesmo;
    - um `MEMBAR` a mais no `WARPSYNC`.
- **O ambiente:** o estágio, o `stage_index` 2 do mesh no slot de tesselação e o endereço do cabeçalho de primitiva em
  `pipelines[Geometry].reserved` são lidos como no Fritchii (`shader_environment.cpp` e `ShaderCache::ReadMeshState`,
  contra o `shader_environment.cpp` da referência).
- **Tradutor e emissão:** já tinham sido comparados em S15.68.
- **O funil do `a95602c`, campo por campo contra o decodificador real** (`SHR`/`SHL` sem sinal e com a proteção para
  32 ou mais, `IADD` com o segundo operando negado, `LOP` OR, `IADD32I`): está certo depois de `f3023d0`.

**Descartado como origem:** o `fc713ed`. Ele troca o `IMAD` por potência de 2 sem soma por um `SHL`, que dá o mesmo
valor em 32 bits, e as cunhas já existiam no `a95602c`.

**Retirado:** a comparação de IR dos 13 programas com e sem `fc713ed`, `1b8f10a` e `a95602c`, feita nesta sessão antes
da bissecção. Os `.ash` do dump já são código Maxwell depois do lowering, então reverter um commit de lowering não muda
nada neles, e a igualdade não prova nada.

**Hipótese que sobra:** o defeito está no que esses dois meshes leem em tempo de execução, não no código deles.

- O primeiro suspeito é a janela de 8 MiB do binding de storage (`gpu-contract-inventory.md` 7.9.22), que só nós temos.
- Os dois leem os vértices pelo ponteiro `c0[0x770]`.
- No log `224839`, a linha `Native storage windows` mostra ~25 mil usos por segundo com a parte além da janela sem
  sincronizar.

**Teste pedido:** o build atual com `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` e `EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB=0`, que é o
binding exato de 7.9.2.

- **As cunhas somem:** a causa é a janela. A correção é tirar a janela dos bindings lidos por task e mesh, por escolha
  automática (`AGENTS.md` 4.1), com contador e caso no `storage-cache-harness`.
- **As cunhas ficam:** sobram o binding e os buffers desse draw. O próximo passo é uma captura do Nsight do draw do
  `7acc35b0`, olhando o buffer de `c0[0x770]` e o payload do task.
- O CQ2 (7.9.41) mexeu nessa área depois de S15.68. O teste deve dizer o commit em que rodou.

**Resultado do teste (usuário, 2026-11-13; `6f846c6`, as duas chaves em `0`; `docs/logs/2026-11-13-janela-zero-6f846c6`,
`anexo-cabana-janela-zero-6f846c6.jpg`):** as cunhas continuam, com tamanho aleatório a cada quadro (usuário), e o
contador do jogo mostra 19 FPS. **Retirado:** a janela de storage como causa das cunhas. Com o binding exato elas
continuam iguais.

Também comparado, sem diferença: nem o Fritchii nem nós inicializamos a memória de workgroup do mesh. Não há
`ConstantNull` nas variáveis de workgroup nem `shaderZeroInitializeWorkgroupMemory` no dispositivo, nos dois.

**Sobra:**

- o código desses dois meshes bate com a referência em valor (verificado);
- o dado lido não depende da janela (medido: uma rodada);
- o que resta é a execução real do SPIR-V emitido com o dado do jogo.

Os próximos passos, por custo:

- **(a)** uma captura do Nsight do draw do `7acc35b0`, com o buffer de `c0[0x770]`, o payload do task e as posições de
  saída;
- **(b)** rodar os módulos SPIR-V emitidos na nuvem num Vulkan por software (lavapipe, se ele tiver `VK_EXT_mesh_shader`),
  com payload e dado sintéticos, para ver quais vértices referenciados ficam sem escrita.

**Revisão das conclusões acima (codador, 2026-11-13; pedida pelo usuário; sobre `bef178e`).** O que muda:

- **Estreitado: "o código bate com a referência".** Vale só para o que foi comparado:
  - o lowering dos três programas, agora com as 34 linhas de `0x812` e as 27 de `0x947` do task lidas (só forma e
    alvos de desvio);
  - as opções do lowering da referência (`tensor`, endereço do código; conferidas no `shader_environment.cpp` dela);
  - a emissão nativa do mesh e as definições das variáveis do mesh, relidas inteiras com a formatação normalizada (a
    diferença grande do arquivo é a emulação em compute da referência);
  - o ambiente e a contagem de grupos do draw.
- **Não comparado:** os passes (`ir_opt`: storage, SSA, propagação de constantes) e o resto do backend. A árvore
  `shader_recompiler` difere da referência em mais de 60 arquivos, e a cópia usada antes só tinha `frontend`.
- **Corrigido:** o task `81abcecd` também só passou a rodar em `a95602c`, porque o pipeline precisa dos dois programas.
  Ele é tão suspeito quanto os dois meshes. Não há evidência de que algum pipeline de mesh nosso desenhe certo: os vasos
  e as plantas podem não ser mesh.
- **Diferenças de comportamento achadas (verificado no código das duas árvores):**
  - **Valor indefinido.** A referência emite zero para registrador ou predicado lido antes de escrito
    (`emit_spirv_undefined.cpp`, `EDEN_NX2_UNDEF_ZERO`, ligado por padrão); nós emitimos `OpUndef`.
    - O task tem 7 `UndefU32` e 7 `UndefU1` no começo; os dois meshes não têm nenhum.
    - Uma análise de fluxo por bit sobre o IR não decide: os caminhos que chegam a condições e ao endereço da escrita
      do payload passam por instruções predicadas pelo mesmo predicado, que a análise não correlaciona (hipótese).
    - O comentário da referência diz que os drivers da NVIDIA dão zero para `OpUndef`; não conferido.
  - **`ConditionalPhi::Fold`** (só nosso, depois do SSA): nos 13 programas muda só o task, onde troca por `false` 8
    Phis de valor `false` na entrada e eles mesmos na volta do laço. Válido (medido: IR com e sem o passe).
  - **Leitura coerente:** a referência decora o storage como `Coherent` quando há `LDG` com cache `CG`; nós não. Não
    avaliado para estes programas.
  - **Base do draw:** a da referência é opt-in (`EDEN_NX2_MESH_FIRST`); por padrão ela ignora o `first`, como nós.
- **Os commits da noite** (`c430a4d` a `da4fcc3`) não mudam as palavras do lowering destes três programas (medido: as
  palavras do lowering de `bef178e` estão todas nos `.ash` do dump de `2a4a2cf`).
- **Para o planejador:** a referência tem um contorno opt-in por título para o Ocarina (`oot_visual_workaround.h`: escala
  a névoa e a exposição por hash de shader). Não é portável aqui (regra do ID do jogo), mas indica onde a luz estourada
  dela nasce.

**Próximos testes, por custo:**

- **(1)** o Fritchii com `EDEN_NX2_UNDEF_ZERO=0` e o cache de shaders dele fora do lugar: se as cunhas aparecerem nele, a
  causa é o `OpUndef` e o porte é de duas linhas;
- **(2)** compilar o tradutor da referência na nuvem e comparar o IR e o SPIR-V dos três programas com os nossos;
- **(3)** a captura do Nsight.

**Teste (1), resultado (usuário, 2026-11-13; `docs/logs/2026-11-13-fritchii-undef-zero`):** o Fritchii v5.8.4 com
`EDEN_NX2_UNDEF_ZERO=0` desenha a cabana normal, com porta, heras e sem cunhas. **Retirado:** o `OpUndef` como causa
(uma rodada; a barra mostrava shaders em preparo, mas a troca do cache de shaders dele não foi conferida).

**Teste (2), feito: o tradutor da referência compilado na nuvem (codador, 2026-11-13).** A árvore `shader_recompiler` e
`common` do Fritchii `4f5c531` foi compilada com o `ir_suite.sh` e um driver de rascunho (não commitado). Os 13 programas
task/mesh do dump de `2a4a2cf` passaram pelo tradutor dela, com o mesmo `.ash` e o mesmo `.env` que passam pelo nosso, e
o IR dos dois foi comparado sem os números de valor (medido):

- **Meshes `7acc35b0` e `bcee6794`:** a única diferença é a referência dobrar as sequências de `XMAD` num `IMul32`
  (`x.lo*c + ((x.hi*c + x.lo*0) << 16)` contra `x*c`). Mesmo valor.
- **Task `81abcecd`: diferença de valor nas 8 conversões `F2I` de f32 para inteiro de 32 bits com sinal.**
  - Nós: `FPClamp32(x, −2³¹, 2³¹)` e depois a conversão. O limite de cima é `INT32_MAX` arredondado para float, que é
    2³¹ e não cabe no inteiro. Para `x ≥ 2³¹` a conversão é de um valor fora da faixa, com resultado indefinido no
    SPIR-V; um NaN também chegava à conversão.
  - Referência (`floating_point_conversion_integer.cpp`, `TranslateF2I`): NaN vira o mínimo antes do clamp, o clamp vai
    até `0x1.fffffep30`, e `x ≥ 2³¹` dá `INT32_MAX` por um select depois da conversão.
  - **Hipótese** de como vira cunha: o task decide por contas em float o que o mesh desenha (o payload). Um valor
    saturado que sai negativo no lugar de `INT32_MAX` inverte os `min`/`max` seguintes e manda índice errado ao mesh.
    Só o jogo confirma.
- **O resto do task:** só os 8 Phis do `ConditionalPhi::Fold`, já conferidos acima.
- **Retirado:** "o tradutor Maxwell só difere da referência em forma" (S15.68). O arquivo do `F2I` estava na lista dos
  que diferiam e não foi lido.

**Correção (`73ec512`; porte de `Frizti/Fritchii` `fritchii-v5.8.4` `4f5c531`, `TranslateF2I`, só o caso f32 → s32):**

- **Código:** `floating_point_conversion_integer.cpp` faz o mesmo que a referência nesse caso. Os casos de 8 bits que
  ela também mudou não entram: nenhum destes programas passa por eles.
- **Efeito em outros jogos:** muda o código gerado de todo `F2I` f32 → s32, de qualquer jogo. Para valor dentro da
  faixa o resultado é o mesmo (o caso novo confere); para `x ≥ 2³¹` e NaN o resultado era indefinido e passa a ser o do
  hardware. Custo: três instruções a mais por conversão; não medido em jogo.
- **Teste novo:** `[native-f2i]` em `native_shader.cpp`.
  - Estrutura: a conversão lê um clamp até `0x1.fffffep30`, cujo operando é o select do NaN.
  - Valor, no executor escalar: 1,75, −1,75, o maior float abaixo de 2³¹, 2³¹, 3e9, +inf, −2³¹, −3e9, −inf e NaN.
  - O executor passou a dar o marcador `0x80000000` para conversão fora da faixa, no lugar de um `static_cast`
    indefinido em C++.
- **Mutações (4, todas derrubam o caso por asserção):** a correção inteira desfeita; o limite do clamp de volta a 2³¹;
  sem o select de `INT32_MAX`; sem o select do NaN antes do clamp. Controle: 18 asserções.
- **Depois da correção:** o IR do task é igual ao da referência, fora os 8 Phis do `Fold` (medido).
- **Rodou:** `ir_suite.sh` `[native-shader]`, caso a caso: 437 casos, 435 passam e 2 morrem por alcançar código não
  ligado na nuvem, os mesmos de fora de S15.70; `msvc-check` com 0 achados nos 2 arquivos (`73ec512`).
- **Só o Windows confirma:** as cunhas sumirem no Ocarina, e talvez a porta e as heras aparecerem. O cache de shaders em
  disco tem de sair do lugar, porque o código gerado mudou. Bananza e FE: abrir e olhar a imagem numa rodada que já for
  acontecer.

### S15.72 Rodada em `e05e3f1`: recusas zeradas, mais objetos e ~3 FPS a mais; cunhas, porta e sombra iguais (planejador, 2026-11-13; partida `073647`, `docs/logs/2026-11-13-noite-e05e3f1`)

**Partida:** Ocarina na cabana, `base`, o `dev` com tudo da madrugada e o `F2I` de `73ec512`. Captura `anexo-cabana-e05e3f1.jpg`.

**Imagem (usuário e captura):** aparecem lâmpadas e objetos que não apareciam; **as cunhas brancas continuam, a porta não
aparece e não há sombra.** Retirados como causa das cunhas: o `SHR` de `f3023d0` e o `F2I` de `73ec512` (uma rodada cada).
Retirada como causa da sombra: a conversão X8_D24 de `bb3a0d2` (S15.69); o log não tem nenhuma linha `No texture
conversion`, ou seja, nenhum par sem conversor foi pedido.

**Log (verificado):**
- **Zero** `Native graphics shader rejected`, **zero** draw sem pipeline (eram 63/s em `34b0d3c` e 140/s em `fc713ed`), zero
  recusa da tabela de 180.225 elementos: S16.6 e S15.70 valem no jogo. Os objetos a mais vêm daí (hipótese: são os draws que
  falhavam).
- **CQ4:** `IsRegionGpuModified` 840 mil/s, 98,5% respondidas pelo mapa de páginas.
- **CQ2, por draw:** storage nativo 1,55 chamadas, 1,22 acertos (79%), 0,04 percurso de `DeviceContiguousSize`; uniform 0,78
  acerto contra 4,26 faltas (15%: o jogo religa endereços diferentes); resolução de storage 0 e 0 (o caminho agrupado não
  passa por ela). Zero uniform não mapeado.
- **Velocidade (uma partida, triagem):** 27,6 FPS na janela de 75 a 95 s (1.587 draws por quadro; trás 28,3 ms ocupada por
  quadro, 17,9 µs por draw) e 28 a 30 FPS nas janelas seguintes; `fc713ed` deu 24,7 FPS com 1.652 draws por quadro, 31,5 ms
  e 19,1 µs. Cenas próximas, não idênticas: o saldo pede as duas no mesmo dia.
- O "Userspace PANIC" continua.

**Decisão:** a sombra passa a ser investigada pelo método que achou diferença concreta nas cunhas (S15.71, teste 2): os
programas que leem o mapa de sombra pelo tradutor da referência e pelo nosso, IR contra IR. P5 do CQ2 não entra (0,04
percurso por draw). O memo de uniform rende pouco aqui; fica, e o FE decide (7.9-D25).

### S15.73 Com o cache de shaders apagado, as cunhas somem e parte da porta aparece; S15.72 corrigido (planejador, 2026-11-13; teste do usuário em `2fd0127`, mesmo código de `e05e3f1`)

**O que o usuário viu (`anexo-cabana-cache-apagado-2fd0127.jpg`, na pasta `2026-11-13-noite-e05e3f1`):** sem cunhas; no vão
da porta aparece a silhueta da porta de madeira, mas branca e estourada; mais plantas e objetos; 26 FPS no contador.

**Por que a partida `073647` não mostrou isso (verificado no log dela):** ela carregou 1.458 pipelines do cache em disco. O
cache guarda o programa **depois do lowering** (S15.71), então nenhuma correção de lowering chega a um programa guardado.

**Retirado de S15.72:** as três retiradas de causa (`f3023d0`, `73ec512`, `bb3a0d2`). A rodada não as testava. O que tirou
as cunhas não está isolado: é algo entre o que o cache guardava e o `dev` atual (lowering de `a95602c` em diante, o `SHR`, o
`F2I`). Os números de velocidade e os contadores de S15.72 continuam valendo para aquela partida.

**Correção de processo (mecânica, `CACHE_VERSION` 38 → 39 no Vulkan e 17 → 18 no OpenGL):** o cache antigo é descartado
sozinho, e a constante passa a subir a cada mudança da saída do lowering (`AGENTS.md` 11). Sem isso, toda rodada depois de
um commit de lowering dependia de o usuário lembrar de tirar o cache do lugar.

**Aberto:** a porta estourada em branco (o draw existe; cor, luz ou textura erradas) e a sombra. As duas podem ser a mesma
falta de luz e sombra: é o que a comparação de IR com a referência (em curso) procura.

**Correção de S15.73 (planejador, 2026-11-13, no mesmo dia; erro meu):** `2fd0127` **não** é o mesmo código de `e05e3f1`:
entre os dois entrou `3782668` (task e mesh como estágios de subgrupo, S15.74), que é a causa achada das cunhas. Logo:
- **retirado:** "o mesmo código com o cache apagado" como explicação do sumiço das cunhas, e a retirada das retiradas de
  S15.72. Elas voltam a valer: `f3023d0`, `73ec512` e `bb3a0d2` rodaram em `e05e3f1` (os dois primeiros são do tradutor
  Maxwell e o terceiro do cache de texturas, que não dependem do cache em disco) e não mudaram as cunhas nem a sombra;
- **o que tirou as cunhas e trouxe parte da porta: `3782668`** (hipótese forte: uma rodada, com duas variáveis mudadas, o
  commit e o cache apagado);
- **continua valendo:** o cache guarda o programa depois do lowering, e o `CACHE_VERSION` novo e a regra do `AGENTS.md` 11
  ficam; a evidência deles é S15.71 e a leitura do código, não esta rodada.

**Partida com log no `dev` de `8a93fa6` (planejador, 2026-11-13; `075604`, mesma pasta; medido, uma partida):** zero recusa
de shader e zero draw sem pipeline; draws de mesh a 803/s (eram ~350 a 430/s), 3.288 grupos/s, nenhum recusado. Na janela de
61 a 81 s: 27,5 FPS (mediana 36,1 ms, p95 40,5 ms), **1.816 draws por quadro** (1.587 em `e05e3f1`: a cena desenha mais,
pelos meshes), trás ocupada 28,2 ms por quadro e **15,5 µs por draw** (17,9 em `e05e3f1`, 19,1 em `fc713ed`). Ou seja: mais
trabalho por quadro pelo mesmo tempo de quadro. A partida carregou 1.286 pipelines do cache novo (versão 39).

### S15.74 Relato: task e mesh sem subgrupo no perfil, a lane saía como a constante 0 (codador, 2026-11-13; `3782668` e `5428491`; classe localizada, porte do Fritchii)

**Antes:** a correção do `F2I` de S15.71 (`73ec512`) não tirou as cunhas (rodada em `e05e3f1`, S15.72). Ela continua
válida como correção de conversão indefinida; como causa das cunhas já está retirada lá.

**Causa achada (verificado no código das duas árvores).**

- `vk_pipeline_cache.cpp` monta `Profile::supported_subgroup_stages` a partir de
  `VkPhysicalDeviceSubgroupProperties::supportedStages`. A nossa lista ia de vértice a compute; a do Fritchii `4f5c531`
  inclui `VK_SHADER_STAGE_TASK_BIT_EXT` e `VK_SHADER_STAGE_MESH_BIT_EXT`.
- Sem o bit do estágio, o backend trata o programa como de uma lane só (`emit_spirv_warp.cpp`, `GetThreadId` e os votos):
  a lane sai como a **constante 0** nas 32 invocações, e as cédulas ficam de uma lane.
- Os meshes `7acc35b0` e `bcee6794` leem a lane uma vez (`LaneId`) e escrevem os vértices `min(N−1, lane)` e
  `min(N−1, lane+32)` (S15.68). Com a lane sempre 0, só os vértices 0 e 32 são escritos; os outros 62 saem da memória de
  workgroup não inicializada. Isso dá o que se vê: cunhas que partem de um ponto certo e vão a posições que mudam a
  cada quadro.
- O task `81abcecd` lê a lane, uma cédula e uma máscara de lanes (`LaneId`, `SubgroupBallot`, `SubgroupLtMask`); os
  meshes de cor (`648b62da` e outros) leem lane, cédulas, votos e shuffles. Todos estavam errados pelo mesmo motivo, o
  que explica a porta e as heras nunca terem aparecido (hipótese até a rodada).
- **Por que escapou:** o caso dos dumps e o `native-mesh-harness` emitiam com o perfil padrão (`0x7f`), sem os dois
  estágios, e a emissão com lane 0 é SPIR-V válido. Nada recusava nem contava.
- **Como foi achado:** depois de o IR dos três programas sair igual nos dois tradutores (S15.71), a comparação seguiu
  para o que alimenta o backend, e o diff do `emit_spirv_warp.cpp` levou ao perfil.
- **Retirado:** "a emissão equivale à da referência" (S15.68 e S15.71) valia para o arquivo do mesh e as definições das
  variáveis; a escolha do caminho de subgrupo vem do perfil, que não tinha sido comparado.

**Correção.**

- **`3782668`:** os dois bits entram em `supported_subgroup_stages` quando o dispositivo os declara.
- **`5428491`:**
  - a conta dos dois bits passa para `video_core/mesh_draw.h` (`ProfileSubgroupStages`), pura, com `static_assert` em
    `vk_pipeline_cache.cpp` contra os enumeradores do Vulkan e do `Shader::Stage`;
  - **recusa de pipeline** `PipelineRefusal::NoSubgroups` em `CheckPipeline`: programa de task ou mesh em dispositivo sem
    subgrupo no estágio dele é recusado, contado e dito na linha `[Mesh]`; `Limits::subgroup_stages` vem de
    `vulkan_device.cpp`, e a linha "Task and mesh shaders" do log passa a dizer "subgroup operations in task … mesh …";
  - **recusa no backend:** operação de lane em programa de task ou mesh sem subgrupo no estágio lança
    `NotImplementedException`, no lugar de emitir uma lane só;
  - o caso dos dumps emite com os dois bits no perfil.
- **Suposição da referência, mantida:** as 32 invocações do workgroup são as 32 lanes de um subgrupo, na ordem de
  `SubgroupLocalInvocationId`. O Vulkan não garante isso; vale nas placas onde a referência roda. Tamanho de subgrupo
  diferente de 32 em task e mesh não é recusado aqui (fica para o planejador decidir).
- **Efeito em outros jogos:** só programas de task e mesh mudam (P6 abaixo); hoje só o Ocarina os usa.

**Verificação na nuvem.**

- `mesh-state-harness`: 11 casos, 98 asserções, em `-O2` (ordem declarada e semente 11) e ASan+UBSan (semente 12); `mutants.py`: 21 de 21 derrubadas por asserção, 4 novas (os dois bits fora da máscara; o bit do mesh lido pelo do task; a recusa desligada; a recusa olhando só o estágio de task).
- `native-mesh-harness`: 12 casos, 4.486 asserções; 15 módulos válidos no `spirv-val` (`vulkan1.3`); P6 idêntico a `3782668` (vértice 300 palavras, geometria 304, fragmento 256); `mutants.py`: as 11 derrubadas por asserção. A nova (a recusa do backend desligada) saiu como sobrevivente na rodada completa porque `REQUIRE_THROWS_AS` falha sem "with expansion", que o script exige; a checagem virou `REQUIRE(refused())` e a mutação foi rodada de novo sozinha, com o controle.
- Caso dos dumps (`[.native-shader-captured]`, 13 programas task/mesh reais, com o backend): os 13 emitem e os 13 módulos passam no `spirv-val`; `7acc35b0`, `bcee6794` e `81abcecd` passam a ler o builtin `SubgroupLocalInvocationId`, e o task tem a cédula de subgrupo.
- `msvc-check`: 7 arquivos conferidos, 0 achados (`5428491`).
- **Não compilam na nuvem:** `vk_pipeline_cache.cpp` e `vulkan_device.cpp` (só a sintaxe pelo `msvc-check`); o build do
  usuário é a primeira compilação.

- **Não rodou:** a suíte `[native-shader]` inteira depois de `5428491` (ele não toca o lowering nem o tradutor);
  `tests.exe`; jogo com `5428491`.

**Windows.**

- **Rodada sem cunhas (usuário, 2026-11-13, Ocarina na cabana; "funcionou, sem flash"; captura e descrição em
  S15.73):** foi em `2fd0127`, com o cache de shaders apagado.
- **Correção a S15.73:** `2fd0127` **não** é "o mesmo código de `e05e3f1`". O `3782668` desta entrega é ancestral dele
  (`git merge-base --is-ancestor 3782668 2fd0127`), então a rodada sem cunhas já tinha os dois estágios no perfil.
- **O que isola a causa, e o que não isola:**
  - a rodada com cunhas mais próxima é a de `73ec512` (captura na conversa; estado do cache não registrado);
  - entre ela e `2fd0127` a única mudança de código é `3782668`;
  - o cache em disco guarda o programa depois do lowering, e o perfil e o backend entram na retradução de cada
    programa carregado; o lowering desses três programas não muda desde o dump de `2a4a2cf` (S15.71);
  - por isso a atribuição a `3782668` é a leitura mais direta (**hipótese forte**, não isolada: o cache foi apagado na
    mesma rodada). A rodada que isola é `e05e3f1` com o cache apagado: com cunhas, a causa é `3782668`.
- **`5428491`, falta:** compilar (primeira compilação dos dois arquivos do Vulkan) e conferir no log a linha "Task and
  mesh shaders", que deve terminar em "subgroup operations in task yes mesh yes". Se sair "no", os pipelines de mesh
  passam a ser recusados com o motivo novo.
- Cache de shaders em disco fora do lugar nas duas (o `0d52200` de outra sessão troca a versão do cache).


### S15.75 Sombra: os dois tradutores dão o mesmo para a amostra do sol; ferramenta `native-ir-diff`; índice de textura além do pool passa a avisar (subagente codador e planejador, 2026-11-13; sem revisão do revisor)

**Método (S15.71, agora ferramenta: `tools/native-ir-diff`, `1b5a3125`):** os mesmos dumps pelo nosso tradutor e pelo do
Fritchii `4f5c531`, IR e descritores comparados. **Cobertura (relato do subagente, uma execução):** 976 programas vs/fs/cs
do Ocarina com `.env`; 964 traduzem aqui e 963 lá; 249 idênticos, 714 diferem, quase tudo em forma. Task e mesh ficaram de
fora (outra sessão). Não comparado: 156 programas sem `.env`, o lowering (os `.ash` já vêm baixados) e o SPIR-V emitido.

**Resultado para a sombra do sol:** a amostra (`TEX.DC` no array 2D de profundidade, `cb2+128`/`136`; `cb0+72` nos computes)
sai **igual** nos dois tradutores, com os mesmos descritores; `emit_spirv_image.cpp` é idêntico byte a byte nas duas
árvores. **Nada foi portado.** O tradutor fica descartado como causa da sombra, dentro do que foi comparado.

**Diferenças de valor achadas, nenhuma portada (a referência é que foge do hardware):**
1. a tabela de sombra das luzes locais (`cb0+0x520`, 76 fragmentos): nós amostramos a tabela por luz; a referência não
   monta o programa de handle e cai numa textura só. O interior mais escuro da referência pode vir em parte disso, não de
   sombra certa (hipótese);
2. handles por draw em `cb0+0x1344`, `0x1312` e `0x288` (~90 programas): a referência liga da palavra do cbuf, nós calculamos;
3. interpolação centroide: nós mantemos, a referência usa o padrão;
4. global contra storage em ~9 computes e vértices, fora do conjunto da sombra.

**Achado por leitura, fora do tradutor:** a referência lê um handle que guarda `índice × 32` (deslocamento do cabeçalho no
pool) como índice no Switch 2 (`textures/texture.h`, `TextureHeaderIndex`). Aqui, índice além do pool ligava a view nula com
uma linha de `Trace`: **falha em silêncio**. Mudança mecânica do planejador (este commit): `VisitImageView` e
`GetSamplerId` avisam com `LogBudget`, e o aviso da view diz se o índice caberia como deslocamento. **Sem mudança de
comportamento:** a próxima rodada diz se isso acontece no Ocarina; se acontecer e couber, o porte de `TextureHeaderIndex`
entra com evidência (inclusive na captura do banco de views).

**Hipótese que sobra para a sombra:** o conteúdo do mapa de sombra, ou qual imagem ou camada chega ao descritor de
profundidade. **Captura que decide (Nsight, cabana):** no draw de luz de `5b1a1b108f91fed5` (ou no dispatch de
`0878be0dcd8108d2`), a imagem ligada ao descritor do array 2D de profundidade: formato, camadas e conteúdo. Tudo 1,0 ou
limpo: o passe que desenha o mapa é o problema; com profundidades dos objetos: é a ligação ou a comparação.

### S15.76 Luz estourada e névoa branca: os dois programas batem com a referência; suspeito passa a ser a leitura de volta da exposição no nível `Low` (subagente codador e planejador, 2026-11-13; sem código)

**Pista de partida:** o Fritchii `4f5c531` tem o mesmo defeito e o esconde com um contorno opt-in por título e por hash
(`ir_opt/oot_visual_workaround.h`: ×0,25 numa soma do compute de névoa `780c0536b89fc89e`, ×0,65 na exposição `cb3[0x38]`
do fragmento `bded5ce917183214`). Não é portável (`AGENTS.md` 4).

**O que foi conferido (relato do subagente, por decodificação e IR; nada medido no jogo):**
- o IR dos dois programas é **idêntico** ao da referência (`tools/native-ir-diff`), e a névoa é uma integração de froxels
  coerente em si: entradas só do `cb3` (CPU) e de três texturas 3D que o compute `ad3861037edff0f5` produz (o mesmo que lê
  a sombra do sol);
- os suspeitos de lowering no caminho (escala do `FMUL`, `MUFU`, `FADD` com modificadores, `F2I`, `FFMA`, amostra 3D)
  conferem campo a campo; a escala do `FMUL` é inferida pelo uso no zip (1/(4·NL·NV) em 429 programas), sem documento do ISA;
- **limite:** os nativos da névoa, da exposição e do `ad38` não estão no zip (só entram recusados e `BRX`), então o lowering
  deles foi conferido só no nível Maxwell;
- o histograma de luminância (`61ce12bf26696683`, nativo no zip) baixa certo, inclusive a agregação por warp.

**Caminho da exposição (verificado no IR):** o tonemap multiplica por `cb3[0x38]`, que a CPU do jogo escreve; a exposição
adaptada vive na GPU numa textura 1×1. A CPU precisa ler de volta um dado escrito pela GPU.

**Hipótese principal:** todas as partidas do Ocarina guardadas rodam com `gpu_accuracy=Low`, e a referência também usa
`Low` por padrão. Nesse nível, textura escrita pela GPU não é descarregada para leitura da CPU (`video_core/accuracy_parts.h`,
`TextureFlush`): a CPU calcularia a exposição com luminância velha ou zero e estouraria a imagem. Explica o sintoma nos
dois emuladores. A névoa pode ser pré-exposta pelo mesmo valor (hipótese).

**Experimentos sem recompilar, por custo:**
1. `EDEN_GPU_HIGH_PARTS=2` (só o flush de texturas), depois `=6`; ou a opção de precisão da GPU em `High`. Mesmo ponto
   fora da cabana e dentro. Se a luz e a névoa normalizarem: vira regra geral (leitura de volta exata para o que a CPU lê
   da GPU), com o custo medido em A/B.
2. `EDEN_NATIVE_FRONTEND=auto` com o cache de shaders fora do lugar: o frontend direto (independente dos dois lowerings).
   Se mudar, o culpado é o lowering.
3. A captura do Nsight de S15.75 (a sombra alimenta o `ad38`, que alimenta a névoa).

**Achado depois, no Fritchii (lido em `4f5c531`; reforça a hipótese, não a prova):** o `buffer_cache.h` dele diz que o CPU do
Ocarina lê ~170 páginas escritas pela GPU por segundo, e que com o pré-descarregamento (`EDEN_NX2_PREFLUSH=1`) **um terço das
cargas do Castle Town saía estourado e tingido** ("dado de exposição velho ou errado"), porque a leitura via a memória antes
de o download chegar; e o `f33124b` liga a mesma lavagem a um acquire liberado antes do produtor. Ou seja: a exposição
estourada nasce de **dado escrito pela GPU que a CPU lê cedo demais**, e a suavização da exposição do jogo mantém o valor
ruim. Aqui o caminho de buffers descarrega sob demanda em qualquer nível; o de texturas não, no `Low` — o teste de S15.76
continua sendo o que decide.

**Pendência de ferramenta:** o dump de nativos só guarda recusados e `BRX`; para conferir o lowering de um programa aceito
falta dumpar o nativo também no sucesso (item para o codador, pequeno).

### S15.77 Dump do nativo dos programas aceitos (planejador, 2026-11-13; mecânica, diagnóstico; sem revisão)

**Por quê:** S15.76 não conseguiu conferir o lowering da névoa, da exposição e do `ad38` porque o dump só guardava o nativo
de programas recusados (`rejected_at`) e com desvio indireto (`brx_stage`); o `.ash` já vem baixado.

**Mudança de código do emulador (`shader_environment.cpp`, `LowerNativeCode`):** com `dump_guest_shaders` ligado, um
programa aceito sem desvio indireto grava também `<id>_native_<endereço>_accepted_stage<N>.bin`, uma vez por endereço. Sem
o dump ligado, nada muda. `tools/dumps/shader_zip.py` conta o tipo novo (`aceito`); `docs/dumps/README.md` diz o nome.

**Rodou:** `msvc-check` 0 achados em `shader_environment.cpp`; `shader_zip.py check`. **Não rodou:** o arquivo não compila
na nuvem; nenhum teste (é escrita de arquivo de diagnóstico). **Só o Windows confirma:** com o dump ligado e o cache fora do
lugar, aparecem arquivos `accepted_stage` ao lado dos `.ash`.

### S15.78 Parecer do lote curto e dos deltas de imagem sobre `84d19a3` (revisor, 2026-11-14)

**Veredito:** `aprovado`. [B] novos abertos: nenhum. Caixa 11/13: S15.63/65, S15.68/70/71/73/74,
`fc713ed`, `1b8f10a`, `98438f9`, `e0e5184`, `746db98`, `f3023d0`, `18e1f21`, `73ec512`, `3782668`, `5428491`;
evolução posterior do lowering conferida no estado integrado.

(Verificado por leitura) IMAD potência de dois com addend RZ vira um SHL sem truncar outro modo; `0x499`/`0x2bf`
passam pela reserva uniforme; comentário D38 mantém a hipótese explícita. Dump depois da tradução em Vulkan/GL,
contagem de não rastreado com hash; SHR fora da largura usa zero ou sinal da **base**, sem derivá-lo do resultado
indefinido; F2I f32→s32 converte só a faixa representável e seleciona saturação depois; voto de condição uniforme
vira a própria condição no programa de índice, sem aceitar voto por lane. Task/mesh entram nos estágios do perfil
e a falta do recurso é recusa. O `CACHE_VERSION` atual já invalida programas das correções anteriores.
Testes de valor/estrutura e mutações dos relatos correspondem aos caminhos alterados; sem [B] novo de fidelidade.

- **[D] S15-D41:** não confundir módulos válidos e cunhas ausentes numa rodada com a correção de luz, sombra e
  folhagem: permanecem os resultados e limites das rodadas S16.34–36. Custo e imagem ficam no lote Windows vigente.
- **Fora do diff:** nada crítico novo nesta peça. M17 é outra peça, bloqueada em 7.9.53; não é aprovado por este parecer.

**Rodou:** só leitura; conferência de relatos/registro, sem repetir asserções e mutações já executadas.
**Não rodou:** corpus, IR, backend, MSVC, jogo, imagem ou A/B. Próximos ids: S15-B9/D42.

## S16. Paridade de shaders com o Fritchii, em estrutura nova (planejador, 2026-11-13; pedido do usuário; sobre `4224a101`)

**Pedido do usuário (2026-11-13):** "pegar e implementar todos os shaders que tem no Fritchii", sem patinar recusa por
recusa, "usando boas práticas, evitando arquivos e estruturas gigantes". **Objetivo:** todo programa nativo que o
Fritchii `fritchii-v5.8.4` (`4f5c531`, a ponta publicada mais nova; o build dos 60 FPS anunciado em 2026-11-12 ainda não
saiu) traduz, nós traduzimos, com teste; e o tradutor sai desta obra **menor por arquivo**, não maior.

### S16.0 Levantamento (verificado nesta sessão, por leitura e contagem; nada rodou)

- **Lowering (`frontend/ampere/lower_to_maxwell.h`):** 229 opcodes aqui, 234 lá. **18 só lá:** `0x2bf` (`UPOPC`),
  `0x367` (`TLD.B.LZ`), `0x36a`, `0xb69` e `0xf69` (`TMML`), `0x59f` (`SURED`), `0x593`, `0xb9d`, `0x998` e `0x99c`
  (acessos de superfície e de memória), `0x499` (shift uniforme), `0x908`, `0xd06`, `0xc07`, `0x724`, `0x243`, `0x987`,
  `0xc3e`, `0xf6c` (variantes uniformes, de constante e de tamanho de formas que temos). **13 só aqui**, das formas
  uniformes que reescrevemos (S3, S5): diferença de organização, não lacuna. **Além disso**, opcodes comuns com formas a
  mais lá (o `SHF` de S15.58 é um caso): só uma comparação instrução a instrução as acha todas (S16.1).
- **Arquivos do tradutor só lá:** `frontend/ampere/geometry_exit.h` (estágio de geometria nativo com rotina de saída),
  `byte_addressed_image.h`, `ir_opt/predicate_mask.h` (booleanos do jogo como 0, 1 e -1), `translate_profile.*`
  (tempo por etapa da tradução, atrás de chave), `info_serialize.*` (o `Info` no cache em disco). **Fica fora:**
  `ir_opt/oot_visual_workaround.h`, que o próprio comentário chama de contorno visual temporário do Ocarina, "not an
  emulator fix" (`AGENTS.md` 4: nada por jogo).
- **Licença e forma do porte:** os dois projetos são GPL-3.0; o porte é **próprio** (`AGENTS.md` 4): ler o código de lá e
  escrever do nosso jeito, na estrutura de S16.2, citando repositório e SHA no commit e no arquivo.

### S16.1 Passo 0: a lista exata, com contagem (ferramenta; localizada)

Procure antes de construir: `tools/native-lowering-diff` já compara o nosso lowering com o de uma referência sobre os
programas dumpados (hoje monta o do Eglantine). Ele ganha:
- **a referência Fritchii** (adaptador da assinatura de `LowerToMaxwell` de lá; o checkout fica fora do repositório, como
  hoje);
- **o modo instrução por instrução:** cada palavra de instrução de todo programa nativo do zip (todas as chegadas, todos os
  jogos) baixada sozinha nos dois lados, classificada (os dois aceitam, só aqui, só lá, nenhum) e agrupada por opcode e
  pela máscara de bits que decide a forma, com a contagem por jogo. A forma que precisa de contexto (predicado uniforme,
  escopo, endereço de chamada) e não fecha sozinha vai para uma lista à parte, com o programa inteiro;
- **o modo programa inteiro** de hoje, sobre o zip inteiro.
Saída: a tabela de trabalho em S16.4 (família, forma, contagem por jogo, onde está lá), e a mesma comparação, por
arquivo, de `ir_opt` e do backend SPIR-V (o que cada diferença faz, em uma linha).

### S16.2 Passo 1: a estrutura nova, provada por saída idêntica (localizada, com desenho curto do contexto)

O `LowerToMaxwellPass` é uma função de 4.270 linhas com 154 `case`, 258 recusas e 120 codificações Maxwell escritas como
número (`history/code-smells-2026-11-12.md`, Smell-D9). A paridade não entra nele.
- **Diretório `frontend/ampere/lowering/`:** `context.h` (o que hoje são as lambdas do `LowerToMaxwellPass`: emitir,
  recusar, predicado, operandos, `uniform_register`, `materialize`, os registradores de rascunho com nome e o verificador
  de rascunho que colide com operando, só de teste); `encodings.h` (as codificações Maxwell com nome, `constexpr`); e
  **um arquivo por família** (shift, uniforme, textura, superfície, atômico, conversão, memória, controle), com uma função
  por opcode e um despacho por tabela.
- **Migração por estrangulamento, nunca de uma vez:** o `switch` atual passa a despachar para a família quando ela existe.
  Uma família sai do `switch` num **commit de movimento puro**, provado por **saída idêntica palavra a palavra em todo
  programa do zip** (`tools/native-lowering-diff/hash.cpp`, que já existe) e pelos casos do `ir_suite` da área.
  Movimento e mudança nunca no mesmo commit.
- **Regra daqui em diante: nada novo entra no `switch` gigante.** Forma nova numa família que ainda está lá faz a família
  sair primeiro.
- **Tamanho:** arquivo até ~800 linhas e função até ~150; quem passar diz por quê na entrega. **Testes novos** em
  `src/tests/video_core/native_lowering/<família>.cpp`, com um cabeçalho comum de ajudantes (fecha Smell-D12 aos poucos;
  o `native_shader.cpp` de 16 mil linhas não cresce).
- **Piloto:** a família de shift, a mesma de S15.59 item 2. Se o item 2 já tiver entrado no `switch`, ela é a primeira a
  sair; se não, o item 2 já nasce na família. O desenho curto do `context.h` (o que ele expõe, o que fica privado) vai ao
  revisor **junto com o diff do piloto** (`AGENTS.md` 2: código antes do desenho é revisado com ele).
- **`code-index.md`** recebe cada arquivo novo no mesmo commit.

### S16.3 Passo 2: o porte, família por família, na ordem da contagem

Ordem pela tabela de S16.1: o que aparece nos programas do Ocarina primeiro, depois Bananza, Kirby e Mario Tennis; dentro
do jogo, pela contagem. Cada família: porte próprio na família nova, **teste de valor** no executor escalar quando ele
cobre a operação (e, quando não cobre, o que falta nele, dito), "programa aceito não muda" no zip, `msvc-check`.
**Onde já sabemos que a referência erra, vale o nosso**, e o relato diz: a tabela do `FSWZADD` `0xeb` (S15.4, pelo NAK);
o `BREAK` sem prova só pela política do B2b; os alvos do `BRX` como `valor/16` (S15.27).

**Fora do lowering**, cada um com a medida que o justifica: `translate_profile` **cedo** (mede o tempo de tradução por
etapa, o que decide as travadas de P-3; atrás de chave de diagnóstico, `AGENTS.md` 4); `geometry_exit` se S16.1 achar
programa de geometria nativo recusado; `predicate_mask` e `byte_addressed_image` pela forma que destravarem;
`info_serialize` só depois de comparar com o nosso cache em disco.

**Desempenho, em cada família:** (a) a tradução roda na criação do pipeline, não por draw; o que pesa é o tempo de
tradução (travadas), e o despacho por tabela não custa mais que o `switch`; (b) o código gerado: forma portada que vira
sequência de várias instruções Maxwell diz quantas no relato, e a forma de uma instrução vem primeiro quando existir;
(c) programa já aceito com saída idêntica (a prova do passo 1) é custo zero nos jogos que hoje rodam.

### S16.2.1 Ordem revista: a reestruturação transversal antes de qualquer forma nova (usuário, 2026-11-13)

Pergunta do usuário: "não é melhor reestruturar antes, como propôs o revisor?" Sim, na parte transversal. O revisor
(`history/code-smells-2026-11-12.md` 5) propôs os passos 1 e 2 do Smell-D9 **para o arquivo inteiro antes da próxima
família** e o movimento das famílias **quando cada uma for tocada**. S16.2 fazia os passos 1 e 2 só no piloto. Fica assim:
1. **Em paralelo, sem esperar:** S15.59 itens 1, 3, 4, 5 e 6 (fora do lowering) e S16.1 (ferramenta, em `tools/`).
2. **S16 P1a, transversal, antes de qualquer forma nova no lowering:** `context.h` extraído com tudo o que as lambdas do
   `LowerToMaxwellPass` fazem; `encodings.h` com todas as codificações Maxwell com nome; os rascunhos com nome e o
   verificador de colisão valendo no arquivo inteiro; o cabeçalho comum dos testes de lowering. Commits de movimento puro,
   cada um provado por saída idêntica palavra a palavra em todo o zip e pelos casos do `ir_suite` da área.
   **Por que antes:** o código da referência usa os rascunhos pela convenção dela, e portar dezenas de formas sem o
   verificador no arquivo inteiro é o erro que só aparece como imagem errada (o `0x4a4` de S5); e todo movimento de família
   depende do contexto extraído uma vez.
3. **S15.59 item 2 (o `SHF`) como piloto** da família de shift, já na estrutura nova.
4. **S16.3, o porte por família**, cada uma saindo do `switch` quando o porte chegar nela (movimento puro primeiro, depois
   as formas). **Não** se movem as 154 famílias de uma vez: o diff ficaria grande demais para revisar e não adianta a
   paridade.

### S16.4 Tabela de trabalho

Preenchida pelo passo 0. Até lá, a lista de S16.0.

### S16.5 Parecer do plano sobre `e40bd75a` (revisor, 2026-11-13)

**Veredito:** aprovado. [B] abertos: nenhum. Peça: S16.0 a S16.4, com a ordem revista em S16.2.1.
O plano serve à compatibilidade pedida, preserva nossas correções conhecidas e concentra as novas formas em consumidores
do contexto comum. A extração transversal vem antes do piloto; o porte por família mantém a revisão pequena. Esta
aprovação é do plano: o contrato concreto do contexto e o diff do piloto ainda passam juntos pelo revisor, como previsto.

- **[D] S16-D1: hash do zip é evidência parcial de movimento puro.** `tools/native-lowering-diff/hash.cpp` resume palavras,
  offsets, tamanho e textura requerida, imprimindo aceitação/erro; não compara todos os campos de `LoweredProgram`
  (`uniform_floor_needed`, offsets de erro, contadores e modo/recusa de barreiras). Também fixa spills ligados,
  endereço `0x1000` e fallback de barreiras quando compilado com ele. Alternativa: ampliar a ferramenta existente para
  comparar o resultado completo nos modos usados pelos consumidores, e manter os testes das formas que não estão no zip.
  Registrar hashes iguais como resumo, sem chamá-los de comparação literal de todas as palavras e contratos.
- **[D] S16-D2: instrução isolada não define a cobertura de uma forma contextual.** Uniformes, controle e relocação podem
  aceitar ou recusar conforme o programa; a lista separada já prevista é necessária. Alternativa: a tabela S16.4 distingue
  cobertura isolada, por programa e só por leitura da referência; não declarar paridade completa a partir do corpus.
  O verificador de colisões, previsto só para teste, ganha caso que falha com rascunho sobre operando e não muda recusas
  de produção num commit rotulado movimento puro.
- **[D] S16-D3: saída idêntica não demonstra custo zero de tradução.** Extração/tabela pode mudar alocações, inlining e
  tempo de compilação; a equivalência só protege o trabalho gerado. Alternativa: usar `translate_profile`/medida do mesmo
  corpus para o custo da tradução e deixar a ausência de regressão em jogo para a rodada que já acontecerá. Não há
  regressão medida que bloqueie o plano.
- **Fora do diff:** nada.

**Rodou:** só leitura do plano, `LoweredProgram`, ferramenta de comparação e estruturas existentes.
**Não rodou:** corpus, harness, mutação, MSVC ou jogo: não há implementação nova nesta peça. Próximos ids: S16-B1/D4.

### S16.6 Relato: paridade de formas no zip (subagente codador, conferido só pelo planejador; 2026-11-13; `66e3bb32..da4fcc39`)

**Sem revisão do revisor (autorização do usuário, S15.69): pendente antes do `main`.** As formas entraram no `switch` atual
(S15-D36); o P1a as move depois por movimento puro.

- **Ferramenta S16.1 (`66e3bb32`):** `LOWERING_DIFF_ALL=1 sh tools/native-lowering-diff/run.sh <dir> <fritchii>/src` lê todo
  programa nativo do dump e agrupa as recusas por opcode e motivo, dos dois lados.
- **Portes do Fritchii `4f5c531`:** sombreamento de registrador para `MOV` `0x202`, `I2FP` `0x245` e `ISETP` `0x20c`
  (`c430a4d8`); `USEL` `0x887`/`0x287` e `UISETP` `0x88c`/`0x28c` sob guarda uniforme (`1bc2cb47`, que também conserta o
  imediato carregado sob o predicado errado); `SEL` com segunda fonte uniforme `0xc07` (`68d6dbbd`); `ULOP3` `0x292` com saída
  de predicado uniforme e sob guarda (`da4fcc39`).
- **Resultado no zip (relato):** 29 programas do Ocarina que o Fritchii aceita e nós recusávamos → 0. Os 1.420 programas
  nativos do zip, de todos os jogos, baixam. Nenhum programa aceito antes mudou de palavras (rede `hash.cpp`).
- **Rodou (subagente):** 4 casos novos com as palavras reais; a suíte `native_shader.cpp` caso a caso, 450 iguais ao binário
  anterior; mutações 18 de 18; `msvc-check` 0 achados. **Conferência do planejador:** leitura do diff do lowering e comparação
  do `0x887` com a referência (`guard_slot`, máscara e imediato incondicional iguais).
- **Não portado:** o que o zip não exercita (outras linhas do `register_pressure.h` da referência, as formas de S16.0 só lidas,
  os arquivos que só existem lá).
- **Só o Windows confirma:** as linhas de recusa `0x292`/`0x887`/`0x202` sumirem e os draws sem pipeline caírem; a imagem
  desses draws.

### S16.7 Coordenação da reestruturação na branch `refactor-lowering` (planejador, 2026-11-13; pedido do usuário)

**Pedido do usuário (2026-11-13):** coordenar numa branch separada a reestruturação dos arquivos grandes do plano, "de
maneira que facilite a alteração sem efeitos colaterais e a localização e edição de pontos específicos do código pelos
agentes". Não há outra sessão mexendo no código (usuário): só os subagentes desta, um por vez.

**Branch:** `refactor-lowering`, criada do `dev` em `23d0131d`; o trabalho roda numa segunda árvore
(`git worktree`), para o `dev` continuar livre para docs. **Nada dela entra no build do usuário** até ser integrada; a
integração é `--ff-only` depois de trazer o `dev` para ela, com a prova refeita no topo.

**Regras de cada commit da branch:**
- **movimento puro:** move ou dá nome, sem mudar comportamento; correção ou forma nova nunca no mesmo commit;
- **prova:** resultado **completo** do lowering idêntico em todo programa nativo do zip, nos modos que os consumidores usam
  (S16-D1 aceita: o `hash.cpp` ganha a comparação de todos os campos de `LoweredProgram`, com e sem geometria, com e sem o
  modo sem barreira, antes do primeiro movimento), mais os casos de lowering do `native_shader.cpp`;
- **mensagem:** o que saiu de onde para onde, e a linha da prova (quantos programas, quais modos);
- o `CACHE_VERSION` não sobe (a saída não muda); `code-index.md` no mesmo commit de cada arquivo novo.

**Ordem (S16.2.1, P1a), em corridas curtas de subagente:**
1. **A:** a ferramenta de prova (S16-D1); `lowering/encodings.h` com todas as codificações Maxwell com nome; os
   registradores de rascunho com nome no arquivo inteiro; e, sem código, a nota de desenho do `context.h` (o que as lambdas
   do `LowerToMaxwellPass` capturam e o que cada família precisa).
2. **B:** `lowering/context.h` extraído; o piloto (família de shift) num arquivo próprio com despacho por tabela; o
   verificador de colisão de rascunho, só de teste.
3. **C em diante:** as outras famílias, uma por corrida, na ordem em que os agentes mais as tocaram (uniformes, textura,
   controle, memória, conversão, atômicos); e o cabeçalho comum dos testes com o `native_shader.cpp` partido por tag
   (Smell-D12).
4. **Depois do lowering, em branches próprias, cada uma com a sua prova:** `GraphicsPipeline::ConfigureImpl` (Smell-D10,
   junto com CQ6) e os gabaritos `texture_cache.h` e `buffer_cache.h` (sem prova de saída idêntica na nuvem: só harnesses
   e o build do usuário, então em passos menores).

**Tamanhos-alvo (S16.2):** arquivo até ~800 linhas, função até ~150.

**Acréscimo (usuário, 2026-11-13): "ir migrando e procurando por problemas, fazendo melhorias de otimização e código limpo
quando for necessário e ir documentando".** A branch passa a aceitar, além do movimento puro, **commits de melhoria**, sempre
separados dos de movimento e com o rótulo no assunto:
- `[EMULATOR CODE][PURE MOVE]`: como acima; prova = resumo idêntico à base.
- `[EMULATOR CODE][CLEANUP]`: limpeza que não muda a saída (código morto, duplicação, nome); prova = resumo idêntico.
- `[EMULATOR CODE][OPT]`: tradução mais barata com a mesma saída; prova = resumo idêntico, e a medida do ganho dita.
- `[EMULATOR CODE][FIX]`: correção que **muda** a saída. Exige: o defeito descrito com a evidência (programa do zip ou
  caso de teste); teste que falha sem a correção; a lista dos programas do zip cujo resumo muda e por quê; a nova base do
  resumo dita no commit; `CACHE_VERSION` subindo (`AGENTS.md` 11). Um defeito só deduzido, sem programa que o exerça, vira
  item documentado, não correção às cegas.
Todo problema achado na leitura entra no relato da corrida e na lista **S16.9, achados da migração**, com o estado
(corrigido em qual commit, ou aberto e por quê).

### S16.8 Corrida A da reestruturação: ferramenta de prova, codificações e registradores com nome (subagente codador, conferido pelo planejador; 2026-11-13; branch `refactor-lowering`, `a3fb8a73..46198314`)

**Só na branch `refactor-lowering`; nada disto está no `dev`.** Sete commits, todos de movimento puro ou nome
(`[EMULATOR CODE][PURE MOVE]` nos que tocam `src/`).

- **Ferramenta de prova (`a3fb8a73`, S16-D1):** `tools/native-lowering-diff/proof.sh <dump> <saída> [<base>]` resume os 12
  membros de `LoweredProgram` de cada programa nativo do zip em 12 modos (spills × geometria × modo de barreira: fallback
  desligado, ligado e NoOp forçado). Um membro novo na struct quebra o build da ferramenta até entrar no resumo.
  **Base em `23d0131d`:** 1.420 programas × 12 modos = 17.040 linhas, sha256 `2a95ec49…ec2c07`. Sensibilidade (relato): um
  bit de um imediato muda 15.740 linhas.
- **`lowering/encodings.h` (`25eaee2b` a `5e1a6d53`):** as 120 codificações Maxwell que eram literais de 64 bits viraram
  nomes (`MaxwellOp::…`, pelos nomes do `maxwell.inc`); 474 usos trocados, nenhum literal sobra.
- **`lowering/registers.h` (`46198314`):** `ScratchA`..`E` (R250 a R254), `ExtendedScratch0`..`9` (R240 a R249),
  `UniformBankBase` (R216), `SavedVectorPredicates` (R238), `UniformPredicates` (R239), `SavedGuardPredicate` (R253);
  718 usos trocados. Ficaram como número, de propósito: `RZ` (255) e ~100 comparações de limite de operando.
- **Rodou (subagente):** a prova depois de cada commit (igual à base); `native-shader-harness/run.sh`; a suíte
  `native_shader.cpp` caso a caso, 456 casos, base contra o topo: resultados idênticos (452 passam; os mesmos 4 de sempre
  falham nos dois); `msvc-check` 0 achados.
- **Conferência do planejador (sonda, 8 s cada):** rodei o `proof.sh` da branch duas vezes, uma sobre o `src` da branch e
  outra sobre o `src` do `dev` (o lowering sem as mudanças): as duas dão o mesmo sha256 da base. **Verificado: a saída
  não mudou.**

**Dois possíveis defeitos vistos na leitura (preexistentes, deduzidos, não testados, não tocados):**
1. formas de textura escrevem em `ExtendedScratch6`..`9` (R246 a R249) conferindo só os próprios operandos; num programa
   sem banco uniforme, cópia assíncrona, matriz nem multiplicação larga, a reserva começa em R250 (ou R248 com spills), e um
   R246/R247 nativo vivo através da instrução seria sobrescrito sem cópia de sombra;
2. `SavedGuardPredicate` é o mesmo registrador que `ScratchD`; nenhuma forma com guarda uniforme escreve R253 hoje, mas nada
   impede.
Os dois vão para o verificador de colisão da corrida B: se ele acusar no zip, viram item com ocorrência; se não, ficam como
deduzidos (`AGENTS.md` 1, ordem 4).

#### S16.8.1 Nota de desenho do `lowering/context.h` (do relato da corrida A; entrada da corrida B)

**Estado por programa** (um por chamada de `LowerToMaxwellPass`; cada passada e cada nova tentativa de piso uniforme
constrói um novo): as entradas (`code`, `verified_traps`, `allow_register_spills`, `geometry`, `native_code_address`,
`barrier_mode`, `barrier_noop`); o que a pré-varredura calcula (`uses_uniform_bank`, `uses_extended_uniform_bank`,
`lowest_extended_register`, `used_low_uniform`, `uses_async_copy`, `uses_matrix`, `uses_signed_wide`, `register_limit`,
`reserved_register`, `has_barrier_break`, `has_indirect_branch`, `cancellation_parent_scopes`); e o que os casos escrevem
(`result`, `relocations`, o estado de barreiras e escopos, `call_targets`, `call_links`, `main_exited`).

**Estado por instrução:** `insn` (cópia mutável, reescrita pelo mapeamento uniforme, pelo sombreamento de registrador e
dentro de casos), `opcode` (remapeado para as formas uniformes) e `original_opcode`, `active_link`, `active_entry`,
`pressure`, `uniform_outside_reserve`, `uniform_predicate_bank`, `uniform_predication`, `native_predicate`,
`guarded_uniform`, `dest`, `predicate` (**mutável dentro de casos; os ajudantes leem o valor corrente**) e `operand_error`.

**Proposta:**
```cpp
namespace Shader::Ampere::Lowering {
struct Relocation { u32 output_index; s64 target; bool call = false; u32 output_target = ~0U; };
struct HalfSource { u32 reg, swizzle; bool absolute, negate; };
struct Program {   // entradas, pré-varredura, result, relocations, FlowState (barreiras, escopos, chamadas, main_exited)
};
enum class Outcome : u8 { Lowered, Refused, Finished };  // o `break`, o `return fail(...)` e o `return finish(index)` de hoje
class Context {    // um por instrução
public:
    Program& program; const u32 index; Instruction insn; u32 opcode; const u32 original_opcode;
    u64 predicate; const u64 dest; const u32 native_predicate; const bool guarded_uniform, uniform_predicate_bank;
    std::optional<u32> active_link; u32 active_entry; RegisterPressure pressure;
    std::string_view operand_error; bool uniform_outside_reserve = false; std::string_view refusal;
    Outcome Fail(std::string_view reason);
    void Emit(u64); u64 Base(u64) const; u64 Cbuf() const; bool ValidCbuf() const;
    u32 UniformRegister(u32); void MovImm(u32, u32); void SavePredicate(); void RestorePredicate();
    u32 Materialize(...); u32 Operand(u32 which, bool floating = true);
    HalfSource HalfSourceOf(u32); void ExtractHalf(HalfSource, u32 lane, u32 target);
    void Xmad(...); void MultiplyLow(...); void MultiplyHigh(...); void RightShiftU64Low(...); void TransposeMatrix(...);
};
}
```
**Família piloto, `lowering/shift.h`** (só cabeçalho: `hash.cpp`, `drv.cpp`, `cfg_cmp.cpp`, o `native-shader-harness` e o
`msvc-check` compilam o lowering como uma unidade de cabeçalhos): uma função por caso (`0x219/0xa19/0xc19`, `0x419`,
`0x819`, `0x299`, `0x899`, `0x499`), corpo movido como está (`insn` → `ctx.insn`, `emit(` → `ctx.Emit(`,
`return fail(index, X)` → `return ctx.Fail(X)`, `break` → `return Outcome::Lowered`). **Despacho:** tabela `constexpr` de
4.096 ponteiros montada das listas `{opcode, função}` de cada família; antes do `switch`,
`if (fn = handlers[opcode]) outcome = fn(ctx); else switch…`, sobre o `opcode` já remapeado.

**Riscos da extração (a corrida B confere cada um):**
1. os casos saem da passada por três caminhos (`fail`, ~258 pontos; `finish`, no EXIT e no RET; e as recusas adiadas
   `operand_error` e `uniform_outside_reserve`, conferidas no epílogo **depois** do sufixo de pressão: a ordem do epílogo
   tem de ficar igual);
2. as relocações são remendadas em `finish` depois do laço e empurradas também por casos que não são de fluxo: ficam no
   `Program`;
3. os dois modos de barreira e as novas tentativas de piso uniforme rodam a passada até ~49 vezes: `Program` e `Context`
   novos a cada passada, tabela sem estado;
4. `predicate` e `insn` mudam dentro de casos e os ajudantes leem o valor corrente: uma família que copie um deles para um
   local antes de chamar um ajudante muda a saída, e o resumo só pega isso nas formas que o zip tem;
5. 24 pontos leem `code[index ± k]`: o `Context` expõe `program.code`;
6. o `opcode` é remapeado antes do `switch` e os corpos testam os dois;
7. os opcodes de uma família também aparecem nas listas da pré-varredura e no mapeamento uniforme: mover a família não move
   essas listas (passo 5 do Smell-D9, uma coluna de tabela);
8. as formas que o zip não tem (S16-D2) só são protegidas pelos casos do `native_shader.cpp`: a comparação caso a caso da
   suíte continua obrigatória.

### S16.9 Achados da migração (lista viva; planejador)

| # | Achado | Onde | Evidência | Estado |
| --- | --- | --- | --- | --- |
| M1 | formas de textura escrevem `ExtendedScratch6`..`9` (R246 a R249) sem que o programa os reserve | `lower_to_maxwell.h`, formas de gather, meia precisão e amostra com bias | deduzido na leitura (corrida A); **o verificador da corrida B não achou nenhuma ocorrência em 5.570 lowerings do zip** (com spills, quase todo programa usa o banco uniforme e a reserva começa em R220 ou abaixo) | `aberto`, só deduzido: sem programa que o exerça, não se corrige às cegas; o verificador fica no teste e acusa se um programa novo cair nisso; **2026-11-13 (S16.26): com os nativos do FE no zip o verificador acha 770 ocorrências em 12 programas do FE, todas no `TEX` escrevendo R248 e R249, só com spills desligados (o modo dos testes, não o do emulador) e sem leitura posterior do registrador nativo: ocorrência no zip, sem efeito demonstrado** |
| M2 | `SavedGuardPredicate` e `ScratchD` são o mesmo registrador (R253) | `lowering/registers.h` | deduzido; nenhuma forma com guarda escreve R253 hoje; **zero ocorrência no zip** (verificador da corrida B, que cobre escrita entre o salvar e o restaurar do predicado) | `aberto`, só deduzido; coberto pelo verificador |

**Critério de busca dos achados (usuário, 2026-11-13): "evitar problemas silenciosos e difíceis de identificar, como os
flashes e a metade da tela preta".** Os dois casos têm a mesma forma: **um caminho de degradação que produz saída válida e
errada sem dizer nada.** As cunhas (S15.74): estágio fora da lista de subgrupos do perfil, e o backend emitia a lane como a
constante 0. A metade preta (`ocarina-plan.md`, O1f): o binding de storage cortado no teto de 8 MiB sem aviso. Em toda
família migrada e em toda corrida de auditoria, procurar e listar aqui:
1. ramo `default`/`else` que emite algo "razoável" em vez de recusar ou contar;
2. valor que depende de um campo do perfil do dispositivo (`Profile`, `RuntimeInfo`, limites) e troca de caminho calado;
3. corte, saturação ou índice fora da faixa resolvidos com um valor padrão (0, vista nula, último elemento) sem contador;
4. leitura de registrador, predicado ou memória nunca escritos (`Undef`, memória de workgroup);
5. `LOG_DEBUG`/`LOG_TRACE` no lugar de erro, aviso limitado ou contador (`AGENTS.md` 5.1).
Cada ocorrência vira: recusa com motivo, ou aviso com `LogBudget` e contador na linha de estatísticas, ou item aberto com a
razão de ficar.

| M3 | **Auditoria das degradações silenciosas do backend SPIR-V e do perfil** (itens 1 a 5 acima, fora do lowering) | `backend/spirv/*`, `vk_pipeline_cache.cpp` (montagem do `Profile`), `ir_opt/*` | motivada por S15.74 | `aberto`: corrida de levantamento depois da corrida B; **levantamento feito em 2026-11-13: S16.16** (3 de prioridade alta, 12 média; nada corrigido ainda); caminhos de tradução e emissão medidos no zip: S16.19 |
| M11 | **O zip não tem nenhum programa nativo do FE nem do Pokopia** (4.773 arquivos do Ocarina, 65 do Bananza, 18 do Kirby, 23 do Mario Tennis). Toda prova "idêntico no zip" e toda medida "nunca ligado no zip" valem só para esses jogos. Duas formas do trabalho do FE (`DEPBAR` com a lista de scoreboard, `HFMA2 .RELU` com a condição negada) usam bits que a linha do Mesa não tem, e só a suíte as pegou | `docs/dumps/shaders.zip` | contagem por título (planejador); achado F1 da corrida E | `aberto`, **bloqueia a integração das recusas novas em modo de recusa**: pedir ao usuário dumps do FE, do Pokopia e do Bananza com o build do `dev` (que já grava os nativos aceitos, `8e52e87b`), e refazer as medidas; até lá, a regra entra em modo de aviso (corrida F); **2026-11-13: o FE entrou** (662 `.ash` e 112 nativos `brx`, S16.24); continuam faltando Pokopia e Bananza, e os nativos aceitos de qualquer jogo |
| M12 | a flag de fonte uniforme (bit 91) segue sem conferência em `FFMA` `c23`/`e23`, `IMNMX` `c17`, `I2FP` `c45` e `SEL` `c07` | `lowering/float.h`, `integer.h` | corrida E (F4) | **corrigido** na branch: `ddc61273` (`FFMA`, `I2FP`), `1c0ce822` (`IMNMX`, `SEL` `c07`) |
| M13 | a lista de opcodes uniformes remapeados existe duas vezes (a cadeia `||` do motor e `RemappedOpcodes` em `dispatch.h`); divergência é pega com recusa ruidosa | `lower_to_maxwell.h`, `lowering/dispatch.h` | corrida E (F2) | **corrigido** na branch: `3cac4b91` |
| M14 | 24 casos de recusa da suíte agora param na regra de bit desconhecido antes da conferência própria da forma, que deixa de ser exercitada por eles | `src/tests/video_core/native_shader.cpp` | corrida E (instrumentação temporária do motor) | **corrigido** na branch: `3cad611c` (cada caso afirma o motivo; cinco não têm bit conhecido que alcance a conferência própria e afirmam o motivo do bit desconhecido) |
| M15 | **O registrador de dado do `ISBEWR` (`0x927`) não é conferido contra a reserva do lowering**: o programa é aceito e o store lê um registrador do próprio lowering (rascunho, predicados salvos, banco uniforme) no lugar do valor nativo. A referência corrigiu isso em `b328477840` ("Ocarina door NaN": a porta da casa do Link virava um brilho branco pelo bloom) | `lower_to_maxwell.h`, o laço de `requires_shadow`; `register_pressure.h` não tem o caso `0x927` | **verificado no código e medido no zip (S16.20):** 10 programas nativos de mesh do Ocarina, aceitos no modo do emulador, com 17 ou 18 stores assim cada | `implementado, aguardando Windows`: portado em `03324236` (S16.21; `CACHE_VERSION` 40/19), conferido pelo planejador contra os casos da referência; 175 stores de 10 programas do zip deixam de ler registrador reservado; é o suspeito da porta "lava" (usuário, 2026-11-13); **paridade de sombra contra a tabela da referência (S16.22): zero vazamento na ponta nos 1.420 nativos; em `29cdf14f` a mesma passada acusa os 175 stores dos 10 programas**; **o defeito estava vivo na sessão do usuário (S16.24): quatro programas de mesh do dump de `8a93fa6` saíram do lowering com 17 ou 18 `ISBEWR` de registrador reservado**; **classe fechada por construção na corrida G (S16.28, `92423518..9c6c3673`): os operandos de registrador são declarados uma vez e lidos por `Context::Reg`, que recusa campo não declarado ou ainda na reserva; o verificador de vazamento independente dá zero na ponta e acusa o `ISBEWR` quando a declaração é desfeita** |
| M16 | **A propagação de constantes não dobra `IMul32` por 0 ou 1 nem recompõe as metades de um `XMAD` por 1.** Na referência (`691c3a066f`), sem isso o rastreio de storage do compute de ambiente do céu do Ocarina (`b76d7b3e9e93093d`) pegava o deslocamento no lugar do ponteiro, ligava um buffer nulo e **o ambiente do céu ficava zero** (materiais e névoa leem esse buffer) | `ir_opt/constant_propagation_pass.cpp`, `case IR::Opcode::IMul32` (só `FoldWhenAllImmediates`) | **verificado no código das duas árvores** (S16.20.1); o programa não está no zip com esse hash, então a ocorrência aqui não foi medida | `implementado, aguardando Windows`: portado em `ce0fdb49` (S16.30; cache de shaders 43/22). **O programa de ambiente do céu está no zip como `b8f58972561fa477`** (32×32, 12 somas atômicas de float): antes ligava só a palavra de deslocamento, depois acha o ponteiro em `c0+0x20`. É um dos programas que o log do usuário (`165754`) lista com acesso não rastreado, então roda na sessão dele. 507 dos 1.686 programas do zip mudam de código; três mudam de descritores |
| M17 | **Sem ligação de storage atrás de ponteiro dinâmico ou carregado da memória.** Na referência (`8262db06fc`): o programa que lê o ponteiro de um array de cbuf em deslocamento calculado liga todos os slots mapeados e escolhe em execução; o que carrega o ponteiro da memória grava `indirect_offset` no descritor e o cache de buffers o resolve na ligação. Lá, sem isso, o passe de culling do Ocarina não achava as transformações e **escondia árvores, folhas, névoa e luz do sol** | `ir_opt/global_memory_to_storage_buffer_pass.cpp`, `shader_info.h` (não há `indirect_offset`), cache de buffers, pipelines de compute | **verificado: o campo e o mecanismo não existem aqui**; os 43 programas com acesso não rastreado de S16.18 são onde isso pode estar vivo (não classificados ainda) | `aberto`, **medido em S16.23: 44 programas do Ocarina (17 vértices, 12 fragmentos, 15 computes) em que a referência liga mais buffers de storage que nós; 42 deles são os nossos programas com acesso não rastreado.** Classe contrato; **fase 1 (`gpu-contract-inventory.md` 7.9.42 e 7.9.43, `a31d5ec1..b7ef48d6`): `implementado, aguardando Windows`; no zip os programas com acesso não rastreado caem de 43 para 5 e os acessos de 2.982 para 203; fase 2 aberta**; suspeito das folhas e da grama ausentes (usuário, 2026-11-13) |
| M18 | **O laço de `requires_shadow` só olha o primeiro registrador de cada campo.** Um operando de vários registradores que começa abaixo da reserva e entra nela (gradientes do `TXD` em R198..R201, um `STG` ou `AST` de 4 componentes a partir de R198 com a reserva em R200) não liga a sombra | `lower_to_maxwell.h`, o laço de `requires_shadow`; `STS`/`LDS` têm guarda própria (`data + count > reserved`) | verificado no código (S16.21) e **medido: zero ocorrência no zip** (S16.22, baldes b-ref e b-ours); o mecanismo foi confirmado com um `TXD` sintético de gradientes em R219..R222 e reserva em R220 (aceito sem sombra nem recusa); os outros opcodes de vários registradores testados são recusados pelas guardas próprias | `aberto`, sem ocorrência em jogo: fecha com os registradores declarados (S16.20.2, guarda 1); **corrigido na corrida G (`bb368c9d`): a decisão de sombra e o acessor olham o intervalo inteiro do operando; `implementado, aguardando Windows` (nenhum programa do zip muda)** |
| M4 | **Verificação de forma frouxa, com risco semântico** (bits da instrução nativa que o caso ignora sem exigir zero; uma instrução diferente seria baixada calada como esta) | `lowering/attribute.h` ALD `0x321`/AST `0x322` (bits 50-63, 72-73, 78, 80-90; se o 78 for `.O`, uma leitura de saída vira leitura de entrada), IPA `0x326` (24-31, 40-63, 72-75, 80, 84-90; se o 80 for `.SAT`, o clamp se perde), `0x957` (nenhum bit conferido); `memory.h` LDC `0xb82`; `warp.h` VOTEU `0x886` (o VOTE `0x806` confere tudo); `control_branch.h` EXIT `0x94d` (só 84-85 e 87-90); `texture_sample.h` TEX `0xb60` (80, 84-86, 91); `float.h` FADD (bit 76, que FMUL e FFMA recusam); `integer.h` SEL/FSEL `0x207`/`0x208` (nenhuma conferência), LEA `0x211`, LOP3 `0xc12`; `multiply.h` IMAD `0x624`, primeiro caminho (abs/neg do operando de cbuf); `bits.h` FLO/POPC; `predicate.h` ISETP (64-71 fora do `.EX`) | medido por sonda de bits da corrida C (troca cada bit de 12 a 104 em até 30 instâncias aceitas por opcode e acusa o que não muda a saída); a consequência de cada bit é deduzida | `aberto`, **sem erro vivo (medido na corrida D, S16.13):** nenhuma instância do zip tem bit ignorado ligado nas formas de risco (ALD, AST, IPA, LDC, VOTEU, EXIT, FADD, SEL/FSEL); as suspeitas caíram (o `.O` do ALD é o bit 79, que já é recusado; o bit 80 do IPA não é `.SAT`). Fecha com a regra de bit desconhecido da corrida E |
| M5 | campos sem uso ignorados em quase toda forma (bits 92 e 96-104; 32-37 e 59-61 das formas de cbuf; Ra/Rc/destino sem uso em MOV, CS2R, S2R, BREV) | todas as famílias | medido pela mesma sonda; baixo risco | `aberto`: os bits 96 a 104 nunca vêm ligados no zip; fecha com a regra de bit desconhecido e as formas declaradas (corrida E) |
| M6 | no modo sem barreira (mitigação S15.22), BSSY, BSYNC e BREAK só conferem o token: bits 20-90 ignorados, e no BREAK também a guarda e a condição | `lowering/control_branch.h`, `control_scope.h` | medido pela sonda | `aberto`: medido, os bits só são ignorados sob o modo sem barreira; a máscara de forma passa a ser a mesma nos dois modos (corrida E) |
| M7 | **troca de caminho silenciosa:** no TEX com bias (`0xb60`) e no TLD (`0xb66`), um segundo binding de textura passa ao modo bindless (handle lido por cbuf) sem contador nem log; as outras formas recusam o mesmo caso com "descriptor buffer conflict" | `lowering/texture_sample.h`, `texture_fetch.h` | lido (corrida C) | `aberto`: contador ou recusa uniforme; decidir vendo quantos programas do zip passam por aí |
| M8 | o `STG` de 64 e de 128 bits vira gravações de 32 bits, sem atomicidade e sem contador; o caminho uniforme do `RED` aceita qualquer operação embora o comentário diga só ADD; o `LDGSTS` confere o descritor e não o usa | `lowering/memory.h` | lido | `aberto`, deduzido |
| M9 | caminhos que o zip não exercita e só a suíte protege: toda a família de matriz; quase toda a de meia precisão; o `BREAK` em modo token (todo `BREAK` do zip baixa no modo sem barreira); os ajudantes de fluxo `BranchesTo`, `BranchesThroughExclusivePathTo`, `EnteredFromOutside` e a varredura de cancelamento (forçados a uma constante, o resumo não muda) | `lowering/matrix.h`, `half.h`, `control_scope.h`, `flow.h` | medido por mutação (corrida C) | `aberto`: é o limite da prova; mudança nesses caminhos pede caso de teste novo antes |
| M10 | código morto que saiu: casos `0x290`/`0x892` inalcançáveis (remapeados antes), ramos repetidos de LOP3 e IADD3, uma recusa inalcançável do `0x424`/`0x624`, restos `false ? … : …` no PLOP3 | `lower_to_maxwell.h` antigo | prova igual à base | **corrigido** na branch: `0cad4f56`, `53c6de58`, `7baa91a0`, `e78d4f0f`, `7ddef7bd` |

### S16.10 Corrida B da reestruturação: contexto extraído, despacho por tabela, duas famílias fora do `switch`, verificador de colisão (subagente codador, conferido pelo planejador; 2026-11-13; branch `refactor-lowering`, `31d1c78c..82b71782`)

**Só na branch.** Seis commits; os que tocam o lowering são movimento puro.

- **`lowering/context.h` (`31d1c78c`):** `Lowering::Program` (estado por passada, com `Fail`, `Finish`, `AddressOf`) e
  `Lowering::Context` (estado por instrução; os 17 ajudantes compartilhados viraram métodos). No motor, os nomes antigos
  são referências aos membros, e as lambdas antigas só encaminham.
- **`lowering/dispatch.h` e `lowering/shift.h` (`a2e2ae26`):** tabela `constexpr` de 4.096 ponteiros, montada das listas
  `{opcode, função}` de cada família; opcode listado duas vezes quebra o build. A família de shift (seis funções) saiu do
  `switch`.
- **`lowering/scan.h` (`7abe672f`):** a parte da pré-varredura que fixa a reserva de registradores.
- **Verificador de colisão, só de teste (`72293ddb`, `82b71782`):** `src/tests/video_core/native_lowering/scratch_collision.h`
  e `.cpp` (tag `[native-lowering]`) e a ferramenta `tools/native-lowering-diff/scratch_check.cpp`. O `ClobbersOperand` do
  `native_shader.cpp` passou a usar o mesmo decodificador.
- **`lowering/uniform.h` (`a124e5d8`):** `UISETP` (`0x28c`/`0x88c`) e `USEL` (`0x287`/`0x887`). **Fica para a família de
  inteiros vetoriais:** `0x290`/`0x292`/`0x890`/`0x892`, que o motor remapeia para `IADD3`/`LOP3` e roda no banco de
  predicados uniformes.
- **Tamanho:** `lower_to_maxwell.h` 4.442 → 3.978 linhas; arquivos novos entre 48 e 349.
- **Rodou (subagente):** a prova depois de cada commit; mutação de um bit em cada família muda o resumo (a tabela é mesmo
  alcançada); `native-shader-harness/run.sh`; a suíte caso a caso, 456 casos idênticos base contra topo; `msvc-check` 0
  achados em 9 arquivos; o verificador sobre 5.570 lowerings aceitos do zip: **0 colisões**, e três mutações que ele pega.
- **Conferência do planejador (sonda):** `proof.sh` no topo da branch: sha256 igual à base; leitura de `dispatch.h` e de
  parte de `shift.h`.
- **Formas sem cobertura no zip (só os casos da suíte as protegem):** `0x299` e `0xa19`.
- **Para as próximas famílias (relato):** as lambdas de fluxo do motor (`branches_to`, `writes_link`,
  `entered_from_outside`) precisam virar métodos antes da família de controle; os corpos leem `reserved_register` e
  `uses_async_copy` por `ctx.program`; **o script de mover reescreveu identificadores dentro de comentários**, corrigido à
  mão: quem mover confere os comentários.

### S16.11 Corrida C da reestruturação: o `switch` acabou (subagente codador, conferido pelo planejador; 2026-11-13; branch `refactor-lowering`, `918a6b20..4cf55322`)

**Só na branch.** 22 commits: 15 de movimento puro e 7 de limpeza, todos com a prova igual à base (sha256 `2a95ec49…`).
Nenhuma saída mudou; `CACHE_VERSION` intocado.

- **`lower_to_maxwell.h`: 3.978 → 223 linhas** (era 4.442 antes da reestruturação). Ficam nele a pré-varredura, o
  remapeamento uniforme, o sombreamento de registrador, a troca do banco de predicados e o epílogo.
- **Famílias em `lowering/`, uma por arquivo, alcançadas pela tabela de `dispatch.h`:** `flow.h` (121 linhas), `integer.h`
  (411), `multiply.h` (337), `bits.h` (213), `predicate.h` (295), `half.h` (247), `float.h` (342), `memory.h` (412),
  `attribute.h` (240), `warp.h` (181), `matrix.h` (153), `texture_sample.h` (450), `texture_fetch.h` (409),
  `control_branch.h` (208), `control_scope.h` (534), além de `shift.h` e `uniform.h` da corrida B. Opcode sem família é
  recusado com "unsupported native opcode", como o `default` fazia.
- **Acima do alvo de 150 linhas por função (movidas inteiras):** `LowerTextureSample` (301), `LowerBreak` (229).
- **Rodou (subagente):** a prova e o `native-shader-harness` depois de cada commit; uma mutação de um bit por família
  (cada uma muda o resumo ou derruba a suíte, salvo os caminhos fora do zip, listados em M9); a suíte caso a caso, 456
  casos idênticos base contra topo; `msvc-check` 0 achados em 18 arquivos; verificador de colisão: 0 em 5.570 lowerings.
- **Conferência do planejador (sonda):** `proof.sh` no topo: igual à base; contagem de linhas dos arquivos.
- **Achados:** M4 a M10 em S16.9. A sonda de bits da corrida C está só no rascunho da sessão; vira ferramenta na corrida D.
- **Falta:** partir as funções longas; a coluna de tabela das listas por opcode da pré-varredura e do remapeamento (Smell-D9,
  passo 5); o caso especial do HFMA2 que ficou no motor.

### S16.12 Padrão de projeto adotado: decodificador dirigido por tabela (planejador, 2026-11-13; pergunta do usuário)

O `dispatch.h` é a primeira metade (opcode → função). A segunda é a forma declarada: cada linha diz **máscara e valor**
dos bits que definem a forma, e o motor recusa qualquer bit ligado que a linha não explique, antes de chamar a função. É
o que fecha por construção a classe M4/M5 (hoje cada caso decide sozinho o que conferir).
- **Já existe e o lowering não usa:** `frontend/ampere/ampere_isa_table.h` (629 linhas geradas do mapa de campos do Mesa NAK
  SM70: por opcode, a máscara dos bits conhecidos) e `isa.h` `FirstUnknownBit`. Só o frontend direto usa.
- **Ressalva:** a tabela descreve a GPU de desktop da mesma geração; pode haver bit que o chip do console usa e ela não
  conhece. Por isso a medida vem antes da regra.
- **Corrida D (ferramenta e medida, sem mudar a saída):** a sonda de bits vira ferramenta em `tools/native-lowering-diff`;
  nova medida sobre o zip: para cada instrução de programa aceito, o primeiro bit que a tabela ISA não explica, por opcode;
  e, por forma de M4, quantas instâncias do zip têm algum dos bits ignorados ligado.
- **Depois (corrida E, `[FIX]` com evidência):** a recusa de bit desconhecido no despacho, e as máscaras por forma nas
  famílias, uma por commit; a prova tem de continuar igual (nenhum programa do zip pode mudar), e cada recusa nova tem caso
  de teste.

### S16.13 Corrida D: medida dos bits no zip e a tabela ISA (subagente codador, conferido pelo planejador; 2026-11-13; branch `refactor-lowering`, `821d261b`)

**Só ferramenta e medida; nada em `src/` mudou.** Ferramentas em `tools/native-lowering-diff/`: `bitprobe.sh` (a sonda da
corrida C: por opcode aceito, troca cada bit de 12 a 104 e classifica em ignorado, recusado ou decodificado) e `isa_bits.sh`
(as medidas abaixo); `probe_corpus.h` carrega o zip sem repetição (1.420 arquivos = 1.394 programas = 334 conteúdos
distintos).

**Números (medido, uma execução; o zip tem Ocarina, Bananza e Kirby Air Riders):**
- **Opcodes sem linha na tabela ISA do Mesa:** só `0x80d` (CSMTEST), 4 instâncias, todas do Kirby.
- **Instruções com bit ligado que a linha ISA não explica: zero**, em 2.397.347 instruções de 160 opcodes (conferido pelo
  subagente com um script independente). Ou seja, **a tabela do Mesa descreve tudo o que o console liga neste corpus**.
- **Experimento (revertido):** a recusa por `FirstUnknownBit` no despacho, para todo opcode com linha, deixa a prova
  **igual à base**.
- **Bits ligados no zip que o lowering ignora:** 37 opcodes, e **nenhum é erro de tradução vivo**. São campos sem efeito no
  valor (o sinal do `IMAD` de 32 bits, a prioridade de despejo do cache em `TEX`/`TLD`/`LDL`, a contagem do `DEPBAR`, o par
  `.64` do `LDG` com `Ra = RZ`) ou campos de valor canônico que o frontend direto exige no mesmo valor (`PT` no `ISETP`
  fora do `.EX`, `RZ` no `Rc` de `LEA` e `LOP3`, a flag de fonte uniforme no bit 91).
- **Conferência cruzada:** dois bits que o lowering decodifica e a linha ISA não conhece: `0xa10` (IADD3 de cbuf), bits 92
  a 95, que só escolhem um caminho geral que os ignora (latente, nunca ligado); e `0xb63` (TLD4), bit 79, meia precisão
  (nunca ligado; a regra ISA não pode recusá-lo sem antes entrar como bit conhecido dessa forma).

**Decisão (planejador):** a regra de bit desconhecido entra na corrida E, com recusa que nomeia o bit e o opcode. É mudança
de comportamento só para programa **fora** do zip (a prova fica igual), e é ruidosa: um programa novo com um bit que não
modelamos passa a ser recusado com motivo, em vez de traduzido calado como outra instrução. **Risco declarado:** um jogo
fora do corpus (Pokopia, se for nativo) pode perder um draw que hoje "funciona" ignorando um bit; a linha de recusa diz
qual, e reverter é um commit. Depois, as formas declaradas (máscara, valor, campos sem efeito e canônicos por subforma),
família por família.

### S16.14 Corrida E: recusa de bit desconhecido e formas declaradas (subagente codador, conferido pelo planejador; 2026-11-13; branch `refactor-lowering`, `8b218d4b..2274f331`)

**Só na branch. Primeiras mudanças de comportamento da branch (`[FIX]`), todas com a prova igual à base:** nenhum programa do
zip muda; mudam só instruções que o zip não tem.

- **Passo 1 (`c1e19b69`):** o motor, antes da família e sobre a palavra crua, recusa o bit que a linha ISA do opcode não
  explica ("native bit N not known for <linha>"), nos dois modos de barreira (fecha M6). Sete opcodes sem linha ganharam
  máscara própria (`0x80d`, `0x34e`, `0x357`, `0x957`, `0x526`, `0x883`, `0x95c`); três formas ganharam bits conhecidos a
  mais, com a evidência no código (`TLD4` bit 79; `DEPBAR` bits 32 a 37; `HFMA2` bit 90). O `IADD3` `0xa10` deixa de
  aceitar os bits 92 a 95.
- **Passo 2 (`b0c35366` a `2274f331`):** `FormBits` e `CanonicalField` (`context.h`), `CheckDeclaredForm` (`dispatch.h`).
  Cada forma declarada diz os bits que decodifica, os sem efeito e os de valor fixo; o motor recusa o resto ("native bit N
  not modelled by <forma>", "native field at N not canonical for <forma>"). O build falha se os papéis se sobrepõem ou
  saem dos bits conhecidos. **Declaradas:** `ISETP`/`FSETP`; `FLO`, `POPC`, `MOV` de cbuf; `IMAD` de 32 bits; `FADD`,
  `FMUL`; `SEL`, `FSEL`, `LEA`, `LOP3` `c12`/`a12`; `TEX`, `TLD4`, `TLD`; `DEPBAR`, `LDL`.
  - **Campos sem efeito declarados, com o motivo:** `IMAD` bit 73 (o sinal não muda os 32 bits baixos); `TEX`/`TLD4`/`TLD` e
    `LDL` 84 a 86 (prioridade de despejo do cache); `DEPBAR` 38 a 43 (a contagem; a espera é descartada ou vira `MEMBAR`).
  - **Campos de valor fixo:** `ISETP` fora do `.EX`, 68 a 71 = `PT`; `LEA` simples, `Rc` = `RZ` e 87 a 90 = `!PT`; bit 91 = 1
    nas formas de fonte uniforme (`c0c`, `c0b`, `d00`, `c12`).
  - **Não declarado, de propósito:** `Rc` = `RZ` no `LOP3` (recusaria `LOP3` reais de três entradas).
- **Faltam declarar:** atributos, warp, controle, meia precisão, matriz, shift, uniformes, e o resto de float, inteiro e
  memória. Hoje ficam só com a regra do bit desconhecido.
- **Testes:** `src/tests/video_core/native_lowering/form_bits.cpp`, 14 casos e 286 asserções; cada recusa nova tem uma palavra
  real do zip com um bit trocado; uma mutação por família.
- **Suíte:** 456 casos idênticos base contra topo. Quatro casos precisaram de ajuste **antes** da regra: dois usavam
  palavras inventadas (corrigidas para as do zip, commits `tests:`), e dois eram formas reais do trabalho do FE que a regra
  recusava por engano (viraram bits conhecidos a mais). Ver M14.
- **Rodou (subagente):** prova igual à base depois de cada commit; `native-shader-harness`; `msvc-check` 0 achados em 16
  arquivos; verificador de colisão 0. **Conferência do planejador (sonda):** `proof.sh` no topo, igual à base; contagem dos
  títulos do zip (M11).

**Decisão do planejador sobre o risco (M11):** as recusas novas **não vão ao `dev` em modo de recusa** enquanto o zip não
tiver o FE e o Pokopia. A corrida F põe a escolha na L4 (`AGENTS.md` 4): política nova com os modos `refuse` (exato) e
`warn` (baixa como antes, conta e avisa com a instrução, o bit e o programa), **padrão `warn`** até os quatro jogos de
referência rodarem sem aviso; a linha `[Policy]` do log diz o modo. Assim a integração não pode tirar draw de nenhum jogo,
e o próprio log das partidas passa a trazer a evidência que falta.

### S16.15 Corrida F: política `native_form_bits`, limpezas e mais formas (subagente codador, conferido pelo planejador; 2026-11-13; branch `refactor-lowering`, `b365ba59..1c0ce822`)

**Só na branch.**

- **Política L4 `native_form_bits` (`b365ba59`):** modos `warn` (**padrão**) e `refuse`. O lowering puro recebe o modo
  como parâmetro (`FormBitsMode`); só `shader_environment.cpp` `LowerNativeCode` lê o registro. As três conferências da
  corrida E viraram uma função, `Lowering::FormCheck`.
  - `refuse`: como a corrida E deixou; a recusa termina com "(policy native_form_bits=refuse; with native_form_bits=warn
    it is lowered as its form, with a warning)".
  - `warn`: a família roda como se a conferência tivesse passado; `LoweredProgram` ganha `form_bit_anomalies` e até quatro
    `form_bit_notes` (deslocamento, opcode, as quatro palavras, o motivo), e o chamador avisa por programa, com
    `LogBudget` por jogo: "ampere frontend: key=… lowers N instructions the form check flags as their form (policy
    native_form_bits=warn; programs with such instructions in this game: M): instruction 0x10 opcode 0x221 […]: native bit
    76 not known for FAdd; …". A linha `[Policy] effective` mostra o modo.
- **Prova:** nos dois modos, os 12 membros antigos de `LoweredProgram` iguais à base (sha256 `2a95ec49…`), e os membros
  novos **zero** nas 17.040 linhas: a conferência não dispara em nenhum programa do zip. **Varredura a mais do subagente
  (rascunho):** 284.580 lowerings com um bit trocado; no modo `warn`, idênticos à árvore de antes da corrida E em todas as
  linhas. **Conferência do planejador (sonda):** `proof.sh` no topo, nos dois modos: igual à base.
- **Testes:** `form_bits.cpp` com 19 casos e 502 asserções; `policy-harness` 49 casos, 64 mutações derrubadas (5 novas);
  5 mutações do lowering derrubadas.
- **Limpezas:** M13 (`3cac4b91`) e M14 (`3cad611c`). **Formas declaradas a mais:** M12 (`ddc61273`, `1c0ce822`).
- **Rodou:** suíte 456 casos, idêntica salvo 6 casos que ganharam asserções em M14; `msvc-check` 0 achados em 10 arquivos,
  `shader_environment.cpp` entre eles; verificador de colisão 0. **Não compila na nuvem:** `shader_environment.cpp`.
- **Faltam declarar:** atributos, warp, `LDG` `0x981`, o resto de inteiro e de float, controle, meia precisão, matriz.

#### S16.15.1 Mitigação declarada: `native_form_bits=warn` como padrão (`AGENTS.md` 4.1)

- **Evidência:** o zip de prova não tem programa nativo do FE nem do Pokopia (M11), e duas formas reais do trabalho do FE
  usam bits fora da linha do Mesa (S16.14). Em `refuse`, um programa de um jogo de referência com um bit assim perderia
  os draws.
- **O que fica relaxado, e para quem:** uma instrução nativa com bit ou campo que a forma não modela é baixada como a
  forma que ela casa, que é o comportamento de antes da corrida E. Vale para qualquer programa; no zip, nenhum cai nisso.
- **Padrão escolhido e por quê:** `warn`, porque o modo exato pode tirar imagem de um jogo que hoje roda, e o aviso entrega
  a evidência sem custo para o jogador.
- **Como voltar ao exato:** `EDEN_POLICY=native_form_bits=refuse` (o cache de shaders em disco não distingue os modos:
  tirá-lo do lugar ao trocar).
- **Log e contador:** a linha `[Policy] effective`; o aviso por programa, com a contagem de programas do jogo que têm
  instruções assim.
- **O que a derrubaria (o destino):** os quatro jogos de referência rodando sem nenhum aviso, com os dumps do FE, do
  Pokopia e do Bananza no zip e as medidas de S16.13 refeitas: o padrão passa a `refuse`. Um aviso num jogo de referência
  vira item (o bit é modificador real ou campo a declarar).

### S16.16 Auditoria M3: degradações silenciosas fora do lowering (subagente de leitura, conferido em parte pelo planejador; 2026-11-13; sobre `fea47768`)

**Grau.** Levantamento por **leitura**, nada compilado nem rodado. Conferidos pelo planejador no código, depois do relato:
H1, H2(a), H3 e M-1 (marcados **[conferido]**). O resto é **relato do subagente**: o caminho de código foi lido por ele,
não por mim. Em toda linha, o **efeito visível é hipótese** até um contador ou uma rodada mostrar ocorrência. A coluna
"Fritchii" compara com a `fritchii-v5.8.4` (`docs/reference/fritchii-v5.8.4-4f5c531/`).

**Alta (caminho que todo programa nativo de compute pode tomar, saída válida e errada, sem log):**

| # | Onde | O que acontece | Hoje avisa? | Fritchii | Menor correção |
| --- | --- | --- | --- | --- | --- |
| H1 **[conferido]** | `backend/spirv/emit_spirv.cpp`, nó `Repeat` | contador de segurança de laço, **ligado por padrão** (`disable_shader_loop_safety_checks=false`): uma variável `Private` por laço, iniciada em `0x2000` e **nunca reposta** quando o laço é reentrado. Passadas ~8.192 voltas somadas em todas as entradas daquele laço numa invocação (laço interno somado sobre o externo), o laço sai | não, nem na tradução nem em execução | igual | **experimento sem recompilar:** uma partida com a opção ligada. Depois: política L4 (desligado, reposição por entrada, teto) e linha de tradução com o número de laços guardados por módulo |
| H2 **[conferido em (a)]** | (a) `ir_opt/global_memory_to_storage_buffer_pass.cpp`, `CollectStorageBuffers`; (b) `spirv_emit_context.cpp`, `DefineGlobalMemoryFunctions` | (a) quando `TrackLowAddress` falha (endereço imediato, ou `IAdd64` com deslocamento não imediato, comum em base + índice·passo), o acesso fica global e **não entra em `untracked_accesses`** (só o segundo caminho de falha conta; é ele que alimenta o aviso S15-D40). (b) em execução, leitura global cujo endereço não cai em nenhum SSBO candidato devolve zero, e a escrita some | (a) não; (b) não tem como em execução | (a) mesma estrutura; o fork também segue ponteiro lido de tabela de ponteiros (`LoadGlobal64`), nós não | (a) mecânica: contar também esse caminho, com o motivo. (b) declarar; opcional, política de depuração que marca a falha num SSBO de diagnóstico |
| H3 **[conferido]** | `backend/spirv/emit_spirv_undefined.cpp` (`EmitUndefU1`, `EmitUndefU32`); origem em `ssa_rewrite_pass.cpp` | registrador ou predicado lido antes de qualquer escrita vira `OpUndef`; `U1` indefinido como condição de desvio é comportamento indefinido em SPIR-V | não | **difere:** o fork emite zero por padrão (`EDEN_NX2_UNDEF_ZERO`; o comentário de lá diz que o hardware lê zero e cita manchas verdes na AMD) | contar por programa os `Undef*` que chegam ao backend e avisar com `LogBudget`; depois política L4 `undef=zero\|undef`, padrão decidido por A/B |

**Média:**

| # | Onde | O que acontece | Fritchii | Menor correção |
| --- | --- | --- | --- | --- |
| M-1 **[conferido]** | `emit_spirv.cpp`, `SetupSignedNanCapabilities` | com `has_broken_fp16_float_controls` (ligado para **NVIDIA** em `vk_pipeline_cache.cpp`, a placa do usuário) e programa que usa fp16, a função retorna cedo e deixa de declarar também o modo **fp32** `SignedZeroInfNanPreserve`. Vale para todo programa nativo com fp16 (HFMA2, HMMA) | igual | localizada: pular só o modo de 16 bits; A/B no Ocarina |
| M-2 | `emit_spirv_warp.cpp`, `StageSupportsSubgroups` | a recusa de S15.74 cobre só task e mesh; compute ou fragmento sem o bit de subgrupos ainda recebe as formas de uma lane (lane 0, voto = o predicado). Improvável na NVIDIA (o Vulkan exige o bit de compute) | o fork não recusa nem em task/mesh | estender a recusa a compute; fragmento, recusar ou contar |
| M-3 | `emit_spirv_barriers.cpp`, `EmitBarrier` | `BAR.SYNC` vira `OpControlBarrier` só com `WorkgroupMemory`; não há `Coherent` em lugar nenhum. Escrita em SSBO ou imagem entre invocações do workgroup pode não estar visível depois da barreira | **difere:** o fork soma `UniformMemory` e `ImageMemory` e decora `Coherent` quando o programa pede (`requires_coherent_global_memory`, `requires_coherent_image_memory`) | porte próprio das duas flags |
| M-4 | `ir_opt/texture_pass.cpp` (teto de array dinâmico de texturas, `UMin` no índice) | array dinâmico dimensionado pelos limites do host (teto 1.024, dividido entre os arrays); índice além dele vai para o **último elemento** | igual | contador ou aviso na tradução quando o teto é menor que o alcance do programa |
| M-5 | `buffer_cache/storage_buffer_size.h`; `buffer_cache.h`, `StorageBufferBinding` | binding de storage NVN (não nativo): sem palavra de tamanho válida, `min(mapeado, 8 MiB)`; endereço não mapeado ou tamanho 0 vira binding nulo com `LOG_DEBUG`. É a forma do O1f (metade da tela preta) no ramo NVN | não comparado | o mesmo contador e `LogBudget` do caminho nativo |
| M-6 | `texture_cache.h`, `VisitImageView` e `CreateImageView` | entrada inválida (endereço 0, ≥ 2^40 ou não mapeado) ou `FindOrInsertImage` sem sucesso liga a vista nula sem log; só o "além do pool" avisa (S15.75) | não comparado | contador por motivo; aviso com orçamento só para endereço não nulo e não mapeado |
| M-7 | `emit_spirv_image.cpp`, `ImageOperands::AddOffset`; forma PTP | deslocamento não constante em amostra, dref ou gradiente é **descartado**; PTP com deslocamento não imediato: aviso sem orçamento, deslocamentos ignorados. Todo tap lê o mesmo texel | igual | recusar, ou contar com orçamento |
| M-8 | `emit_spirv_image.cpp`, `EmitImageSampleImplicitLod` | fora do fragmento, o LOD é forçado a 0 e **o bias é descartado** | igual | contar quando há bias fora do fragmento, ou recusar |
| M-9 | `spirv_emit_context.cpp`, funções de atributo indexado | ALD/AST com índice que não casa com atributo declarado: leitura 0.0, escrita descartada | não comparado | recusar quando o conjunto é conhecido; senão contar |
| M-10 | `frontend/maxwell/translate/impl/move_register.cpp`; `vote.cpp` | MOV com máscara diferente de 0xf e 0x1 é pulado (destino velho ou indefinido); `VOTE` em vértice, tesselação e geometria não faz nada. `LOG_WARNING` por tradução, sem contador | não comparado | recusar; falta conferir se o lowering emite outras máscaras |
| M-11 | `buffer_cache.h`, `ObtainBuffer` (usado por `DispatchIndirect` e pelo caminho de DMA) | endereço de argumento indireto não mapeado recebe o buffer nulo: é caminho de **comando**, que `AGENTS.md` 4 quer exato | não comparado | recusar ou pular com contador |
| M-12 | `emit_spirv.cpp`, `SetupDenormControl` | "flush e preserve no mesmo shader": nenhum modo declarado; preserve sem suporte: só `LOG_DEBUG` | igual | contador |

**Baixa (improvável na NVIDIA do usuário, ou exótico), só a lista:** sem `int64` no host, leitura/escrita global dá zero ou
some (aviso por instrução, sem orçamento); atômicos de 64 bits e `StorageAtomicU32x2` caem em código não atômico; leitura de
imagem sem formato sem `shaderStorageImageReadWithoutFormat` dá zero; escrita de layer, viewport index e viewport mask
descartada sem suporte (as duas primeiras sem log); decoração `NonUniform` omitida sem suporte; subgrupo do host menor que
32 sem nenhuma flag (`warp_size_potentially_larger_than_guest` cobre só o maior); rebaixamentos fp16→fp32, fp64→fp32 e
int64→int32 calados; barreira dentro de fluxo de controle removida na Intel; demote → `OpKill`; `FMin`/`FMax`/`FClamp` com
NaN (o fork usa `NMin`/`NMax`); `clip_distance_written` é `static` num cabeçalho (uma cópia por unidade de tradução: a
conferência do prólogo é morta e funciona por acaso, `AGENTS.md` 5.2); `color_output_types` só é preenchido no MoltenVK
(alvo inteiro recebe saída declarada float); índice de BRX fora da tabela → `OpUnreachable`; memória de workgroup não
inicializada (como as cunhas de S15.74 apareceram): uma política de diagnóstico que a zera tornaria a falha determinística.

**Perfil (`Shader::Profile`, `HostTranslateInfo`, `RuntimeInfo`).** Todo campo que o construtor do Vulkan preenche tem o
mesmo valor no fork. Só no fork: `max_compute_shared_memory_size`, `has_broken_spirv_fragment_shuffle` (AMD),
`support_cooperative_hmma*`, `max_per_stage_descriptor_storage_buffers`, `support_byte_addressed_r16`. Só aqui:
`support_buffer_texture_handles`, `support_null_descriptor`, `accept_float_handle_arm`, `max_buffer_texture_elements` (não
preenchido pelo cache; vale o padrão 16.384, e acima disso o programa é recusado, com ruído).
`support_viewport_index_layer_non_geometry` olha só a extensão EXT, não o recurso `shaderOutputLayer` do Vulkan 1.2.

**Não coberto:** `emit_spirv_mesh.cpp` a fundo (os cortes já são contados, S15.44); o corpo de `lower_fp16_to_fp32` e
`lower_int64_to_int32`; `geometry_compaction_pass`; os backends GLSL e GLASM; os fallbacks de execução de
`vk_texture_cache` e `vk_buffer_cache`; as conversões de `maxwell_to_vk`.

**Estado depois da revisão de S16.18:** H2(a) medido em zero nos 816 programas do zip (hipótese retirada para eles); H3
medido em 413 de 816, com duas fontes estruturais, e a linha de log corrigida (`d28a1cfe`); a política `undef=zero` e a
escrita inicial de `UniformPredicates` ficam abertas, sem ocorrência em jogo.

**Estado em 2026-11-13, depois de S16.17:** os contadores de H2(a) e H3 e a recusa de M-2 para compute estão no `dev`
(`c0562ae0..8630bc2d`), `implementado, aguardando Windows`; H1, H2(b), a política de H3, M-1 e M-3 a M-12 seguem abertos.
Achado novo do codador, fora do escopo e não corrigido: a junção VertexA+B (`MergeDualVertexPrograms`) não soma os acessos
globais não rastreados do VertexB (só programas do Switch 1; hipótese de efeito pequeno).

**Decisão do planejador (ordem; escrita antes de S16.17):**
1. **H1 primeiro, porque o teste é de graça** e a falha é exatamente "válido e errado": entra na linha da luz estourada de
   `windows-pending.md` como uma quarta partida, com a opção de depuração dos laços ligada. Não é a explicação da névoa
   branca até a partida dizer (hipótese).
2. **Contadores de H2(a) e H3** (mecânica: um incremento e uma linha com `LogBudget` em caminho de tradução, fora do
   caminho quente): a próxima partida do Ocarina diz se algum dos dois está vivo. A política de H3 (`undef=zero`) é porte
   com evidência do fork e muda saída de shader: entra com `CACHE_VERSION` novo e A/B.
3. **M-1 e M-2** (localizadas, do tamanho de uma linha cada): M-1 muda a saída de todo programa com fp16 na NVIDIA, então
   também pede `CACHE_VERSION` e A/B; M-2 fecha a forma que S15.74 deixou aberta.
4. M-5 e M-6 (contadores no cache de buffers e de texturas) depois; M-3 pede porte próprio com desenho curto (muda a
   emissão de todo compute com barreira).

### S16.17 Relato: contadores de H2(a) e H3 e recusa de compute sem subgrupos (codador; 2026-11-13; `60b372e..8630bc2`)

```text
Item: S16.16 H2(a), H3 e M-2. Commits: `60b372e..8630bc2` (3 commits de código) e o deste relato. Relato: `native-shader-gaps.md` S16.17.
Harnesses: ir_suite: '[storage-untracked]' 1 caso / 6 asserções (3 na base); '[undefined-values]' 1 caso / 12 asserções (novo); 'Compute ballot reduction*' 1 caso / 680 asserções (828 na base: o modo 4 agora só afirma a recusa); suíte inteira com o backend, caso a caso contra `60b372e`: 457 casos (456 na base), 428 verdes (427 na base), os mesmos 29 não verdes nos dois braços; '[native-shader]' 363 casos, 1 falha igual à da base. native-mesh-harness (Sirit v1.0.5): 12 casos / 4.486 asserções; spirv-val vulkan1.3: 15 módulos válidos; P6 idêntico a `60b372e`.
Mutações: 5 de 5 derrubadas por asserção (H2a: incremento tirado; H3: incremento tirado, zeragem tirada, U1 e U32 trocados; M-2: braço de compute da recusa tirado); controle: os três casos verdes sem mutação.
msvc-check: 9 file(s): 8 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `shader_cache.cpp`, `vk_pipeline_cache.cpp` (só sintaxe pelo msvc-check), `gl_shader_cache.cpp` (msvc-check: not checked, falta glad).
Só o Windows confirma: se H2(a) e H3 estão vivos no Ocarina (as linhas abaixo); que nenhum pipeline de compute passa a ser recusado.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (um incremento por instrução no passe de coleta e uma linha por programa traduzido).
Lacunas locais decididas: nomes dos campos; o filtro "só nativo" do H3 fica no aviso (`NoteUndefinedValues`, parâmetro `native` de `HasNativeRegisterCopies`), a contagem vale para todo programa; teste do M-2 ampliado no caso existente de compute, não no `native-mesh-harness` (o `MeshProgram` é só task e mesh).
Parei por: fim da entrega.
```

**O que mudou, por item.**
- **H2(a)** (`c0562ae`, mecânica): `global_memory_to_storage_buffer_pass.cpp`, `CollectStorageBuffers`: o caminho em que
  `TrackLowAddress` falha passa a contar (`StorageInfo::no_low_address_accesses`), e o passe grava a contagem no campo novo
  `Shader::Info::untracked_global_no_low_address`. `shader_cache.cpp`, `NoteUntrackedGlobalAccesses` (o aviso S15-D40, mesmo
  `LogBudget`): dispara também quando só a contagem nova é diferente de zero, e diz as duas separadas. Vale para todo programa
  (Switch 1 e nativo), como o S15-D40. Saída do shader inalterada (verificado: P6 e suíte iguais à base).
- **H3** (`e9c69cb`, mecânica): `collect_shader_info_pass.cpp`, `CollectShaderInfoPass`: conta os `UndefU1` e `UndefU32` que
  sobram no programa (o passe roda depois da eliminação de código morto em `translate_program.cpp`; `LayerPass` e
  `VendorWorkaroundPass`, que vêm depois, não criam `Undef`) nos campos novos `Shader::Info::undefined_u1_values` e
  `undefined_u32_values`; zera os dois no começo, porque o programa VertexA+B fundido parte de uma cópia da info do VertexA
  (sem isso contaria duas vezes). `shader_cache.cpp`, `NoteUndefinedValues` (novo, com `LogBudget`), chamado nos mesmos quatro
  lugares do S15-D40 (`vk_pipeline_cache.cpp` e `gl_shader_cache.cpp`, gráfico e compute) com `env.HasNativeRegisterCopies()`:
  só programa nativo é dito. Nada muda no que é emitido (sem troca por zero).
- **M-2** (`8630bc2`, localizada): `emit_spirv_warp.cpp`, `StageSupportsSubgroups`: a recusa de S15.74 cobre também
  `Stage::Compute`, com a mesma `NotImplementedException` e a mensagem com o nome do estágio. **O fragmento continua aberto**
  (forma de uma lane, como antes), assim como vértice, tesselação e geometria. Efeito esperado na NVIDIA do usuário: nenhum
  (hipótese: o Vulkan 1.1 exige o bit de compute nos estágios de subgrupo, e o cache tira o bit do dispositivo).

**`Shader::Info` e o cache em disco** (verificado): a info não é serializada (o cache guarda os ambientes e, nos nativos, o
código baixado) nem comparada (`operator==`, `sizeof`, hash: nenhum uso); os campos novos não pedem `CACHE_VERSION`.

**Procure antes de construir.** H2(a): reaproveitados o contador e o aviso do S15-D40 (`NoteUntrackedGlobalAccesses`) e o caso
`[storage-untracked]`, ampliado. H3: o mesmo modelo do S15-D40 (contagem na `Info`, aviso com `LogBudget` no cache de
pipelines, onde há o hash); o critério "nativo" é o `HasNativeRegisterCopies` que a tradução já usa; caso novo
`[undefined-values]` ao lado do `[storage-untracked]`. M-2: procurei o texto da exceção e `supported_subgroup_stages` nos
testes: a recusa de task e mesh está em `native_mesh.cpp` (`MeshProgram`, só task e mesh); o caso "Compute ballot reduction
retains dynamic predicates and requires a 32-lane subgroup" de `native_shader.cpp` já tinha o modo 4 (compute sem estágios de
subgrupo), que afirmava a forma de uma lane; agora afirma a recusa e a mensagem. Nenhum harness novo.

**O que a próxima partida do Ocarina deve mostrar** (classe `Shader`, nível `Warning`; só existe se o caso ocorrer):
- H2(a), na linha que já existia: `Storage buffer failed to track for <n> global accesses of program <hash>, and <m> more had
  no low address to track, using global memory fallbacks (programs in this game: <k>; in the process: <p>)`. `<m>` maior que
  zero é H2(a) vivo.
- H3: `Native program <hash> reads values never written: <a> undefined 32-bit values (registers) and <b> undefined 1-bit
  values (predicates or flags), emitted as OpUndef (programs in this game: <k>; in the process: <p>)`.
- M-2, se ocorresse (não se espera): `Compute pipeline <hash> (key hash <hash>) failed: Lane operation in a compute program
  without subgroup operations in that stage`.

**Fora do escopo, visto e não mexido.** `MergeDualVertexPrograms` copia a info do VertexA e junta a do VertexB por
`JoinStorageInfo`, que não soma `untracked_global_accesses` (nem o campo novo de H2a): os acessos não rastreados do VertexB
somem do aviso no programa fundido (preexistente; só programas do Switch 1 com VertexA, hipótese de efeito pequeno).

### S16.18 Parecer e medida: revisão funda da entrega S16.17 (planejador, a pedido do usuário; 2026-11-13; sobre `c0562ae0..8630bc2d`)

**O que foi feito além da leitura do diff de 2026-11-13.** Conferido no código: a ordem dos passes (a contagem de H3 roda
em `CollectShaderInfoPass`, depois do último `DeadCodeEliminationPass` de `TranslateProgram`, e nenhum passe posterior cria
`Undef`); a reposição dos dois contadores antes de contar (a junção VertexA+B parte de uma cópia já contada); os quatro
pontos de chamada; e, para a recusa de M-2, que o bit de compute do perfil vem direto do dispositivo no Vulkan e que o
perfil padrão (`0x7F`) o inclui (`Stage::Compute` é o bit 5). **Medido, que é o que a entrega não tinha:** os contadores
de H2(a) e H3 são propriedades da tradução, então foram medidos nos programas do zip (`docs/dumps/shaders.zip`), sem
esperar o Windows. Nada do que o codador rodou foi repetido.

**Método.** O caso oculto `[.native-shader-captured]` (`native_shader_captured.cpp`), que já traduzia os dumps de compute,
task e mesh, com uma linha de relatório por programa. Ficou como ferramenta: `EDEN_NATIVE_INFO_REPORT=<arquivo>`
(`0f684e59`). Para os estágios de fragmento e de vértice usei uma sonda só da sessão (o mesmo laço de task/mesh aceitando
`_fs`/`_vs`, com um ambiente **sem as leituras de cbuf** do `.env`): 299 de 527 fragmentos e 366 de 453 vértices
traduziram; 182 pararam em "Buffer-backed textures…" e 133 têm `.env` do formato antigo. De compute, 138 de 152 traduzem
(13 param em "constant read…", 1 no CFG; não conferi se é falta de `.env`, hipótese). Total medido: **816 programas**
(806 do Ocarina, 6 do Kirby, 4 do Mario Tennis). Grau: medido por mim, uma passada; os números de compute, task e mesh
repetem com a ferramenta commitada.

| Jogo, estágio | Programas | Com valor indefinido (H3) | …usado direto por instrução que não é phi | Sem endereço baixo (H2a) | Com acesso global não rastreado (S15-D40): programas / acessos |
| --- | --- | --- | --- | --- | --- |
| Ocarina, compute | 128 | 86 | 67 | 0 | 14 / 870 |
| Ocarina, fragmento (sonda) | 299 | 196 | 125 | 0 | 12 / 904 |
| Ocarina, vértice (sonda) | 366 | 117 | 0 | 0 | 17 / 1.208 |
| Ocarina, mesh e task | 13 | 10 | 7 | 0 | 0 |
| Kirby e Mario Tennis, compute | 10 | 4 | 1 | 0 | 0 |
| **Total** | **816** | **413** | **200** | **0** | 43 / 2.982 |

**Achados.**

- **R1 [B] (tardio; a falha é do pedido do planejador, não do codador): o aviso de H3 dispararia em metade dos programas
  do jogo, com uma frase que não é verdade.** A linha dizia `reads values never written`, em nível Warning. Um `Undef` que
  sobra é "sem escrita em algum caminho", não "lido": 213 dos 413 programas só o têm como operando de phi. Os 200 com uso
  direto vêm de duas fontes estruturais, lidas no IR de dois programas:
  1. **a troca de bancos de predicado do nosso lowering** (`lower_to_maxwell.h`, entrada e saída de região uniforme;
     `lowering/uniform.h`): `P2R` dos predicados vetoriais para `SavedVectorPredicates` e `R2P` de `UniformPredicates`
     (R239), que na primeira entrada **nenhuma instrução escreveu**. Sai como `SelectU32(indefinido, 1<<n, 0)` e
     `BitFieldUExtract(indefinido, n, 1)` (programa `b4e26f9e94205c55_cs`); está em ~65 programas de compute, ~65 de
     fragmento e 6 de mesh, e em nenhum de vértice;
  2. **saída de fragmento sem escrita de cor:** um caminho que termina sem escrever R0 a R3 e o epílogo copia esses
     registradores para a cor (`b7bd625f79e3ced1_fs`, um teste de alfa: o ramo que não descarta escreve a cor de
     registradores nunca escritos). É o caso que o comentário do Fritchii descreve (`emit_spirv_undefined.cpp` da
     `fritchii-v5.8.4`: manchas verdes na AMD; lá diz que hardware e driver da NVIDIA dão zero).
  **Corrigido em `d28a1cfe`:** a linha passa a Info e diz `has values with no write on some path`. Os contadores ficam.
- **R2 [D]: H2(a) não ocorre nos programas nativos do zip** (0 em 816). A hipótese da auditoria ("comum em base +
  índice·passo") fica **retirada** para esses jogos; o contador continua, porque é barato e os jogos do Switch 1 não foram
  medidos. O que existe e já era avisado são os acessos não rastreados de S15-D40: 43 programas, 2.982 acessos, que em
  execução dependem do caminho de H2(b) (zero se o endereço não cai em nenhum SSBO candidato).
- **R3 [D], método:** contador de propriedade da tradução mede-se primeiro no zip. Entra no pedido dos próximos (M-4,
  M-7 a M-10 de S16.16 são desse tipo; M-5, M-6 e M-11 são de execução e só o jogo responde).
- **R4 [D]: o que H3 deixa de fato em aberto.** Com `OpUndef`, os predicados uniformes iniciais e a cor de um caminho que
  não a escreve ficam à escolha do driver. Na placa do usuário o efeito esperado é nenhum, e há evidência arquivada que eu
  não tinha consultado ao escrever isto: a captura `docs/logs/2026-11-13-fritchii-undef-zero/` mostra o Fritchii com
  `EDEN_NX2_UNDEF_ZERO=0` (isto é, emitindo `OpUndef`) na cabana, com a imagem certa (S15.71). Vale para a referência na
  NVIDIA do usuário; para o nosso tradutor continua dedução. Duas correções possíveis, nenhuma feita: (i) no backend, política `undef=zero`, porte
  do fork (muda a saída de metade dos programas: A/B e `CACHE_VERSION`); (ii) no lowering, escrever zero em
  `UniformPredicates` na entrada do programa que usa predicado uniforme (na branch `refactor-lowering`; cobre só a fonte
  1). Fila: defeito deduzido, sem ocorrência em jogo (`AGENTS.md` 1, ordem 4); vale junto do primeiro teste em AMD ou se
  uma captura mostrar cor indefinida.
- **R5 [D], lacuna de ferramenta:** o caso oculto não traduz os dumps de fragmento, vértice e geometria (~980 arquivos do
  zip). A sonda mostrou que basta aceitar esses nomes e dar ao ambiente as leituras de cbuf do `.env` e o suporte a handle
  de textura em buffer. Fica como pedido de ferramenta, não feito.
- **M-2 e H2(a), código:** sem achado. A mudança de asserções do caso de compute (828 → 680) é a forma de uma lane que
  deixou de existir para compute.

**O que muda no que se espera do Windows:** as perguntas (1) e (2) da linha "Contadores da auditoria M3" de
`windows-pending.md` estão respondidas pelo zip (não e sim, respectivamente). Fica só a (3): nenhum compute recusado.


### S16.19 Relato: cobertura dos dumps de fragmento e vértice no caso oculto, e medida dos caminhos silenciosos no zip (codador; 2026-11-13; `4ec72ae` e o commit deste relato)

```text
Item: S16.18 R5 (ferramenta) e medida de S16.16 M-3, M-4, M-7 a M-10, M-12 e H1 no zip. Commits: `4ec72ae` (1 commit, só teste) e o deste relato. Relato: `native-shader-gaps.md` S16.19.
Harnesses: caso oculto `[.native-shader-captured]` (ir_suite com o backend do native-mesh-harness, Sirit v1.0.5) sobre o zip extraído: 3 casos; compute 152 programas, as mesmas 14 falhas antes e depois; task e mesh 13, verde antes e depois; fragmento 454 de 455 com `.env` atual traduzem e emitem, vértice 392 de 392; 997 módulos válidos no spirv-val --target-env vulkan1.3; linhas de EDEN_NATIVE_INFO_REPORT de compute, task e mesh idênticas byte a byte às de `ef40b6a4`.
Mutações: 1 de 1 derrubada (host sem handles de textura em buffer: 182 fragmentos falham com "Buffer-backed textures…"); controle: a falha única de antes.
msvc-check: 1 file(s): 1 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `ef40b6a4`).
Não compilou na nuvem: nenhum (só código de teste).
Só o Windows confirma: nada desta entrega (ferramenta de nuvem); os caminhos medidos na parte B dizem o que vale pedir a uma partida.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (só teste).
Lacunas locais decididas: caso novo em vez de alargar o de task e mesh; host e perfil da NVIDIA só no caso novo; tipo de textura Color2D; variável EDEN_NATIVE_SHADER_GFX.
Parei por: fim da entrega.
```

**Parte A: o que mudou (`4ec72ae`, só teste, nenhum código do emulador).** `native_shader_captured.cpp` ganhou o caso "Dumped
fragment, vertex and geometry programs translate and emit with their environment" (`[.native-shader-captured]`): todo
`*_fs.ash`, `*_vs.ash` e `*_gs.ash` cujo `.env` traz estágio e cabeçalho (`f23deb3` em diante) é traduzido como o caso de task e
mesh já fazia (o `.ash` a partir do deslocamento inicial, o CFG em início + `sizeof(ProgramHeader)` como `CreateGraphicsPipeline`,
toda palavra de cbuf tirada do `.env`, e leitura que o emulador não fez derruba o programa) e, com `EDEN_NATIVE_SPIRV_CHECK`,
emitido depois de `ConvertLegacyToGeneric`, como o cache de pipelines faz. Dump sem `.env`, ou com `.env` de antes dos campos de
estágio e cabeçalho, é **contado como pulado** e dito num `WARN` (aparece mesmo com o caso verde) e no `INFO` da falha; não
falha o caso. Para task e mesh continua falha, como antes. `EDEN_NATIVE_SHADER_GFX` filtra pelo nome; `EDEN_NATIVE_IR_DUMP`,
`EDEN_NATIVE_INFO_REPORT` e `EDEN_NATIVE_SPIRV_OUT` valem como nos outros dois casos (`env-switches.md` e `code-index.md`
atualizados).

**Host e perfil (verificado no código; os limites do dispositivo são hipótese).** `UserHost` e `UserProfile` imitam a máquina do
usuário: o que `vk_pipeline_cache.cpp` deriva do driver ou de política vem como ele faz para NVIDIA (`needs_demote_reorder` falso,
`support_conditional_barrier` verdadeiro, `has_broken_fp16_float_controls` verdadeiro, `accept_float_handle_arm` verdadeiro pelo
modo 0 da política, `support_buffer_texture_handles` pelo `shaderSampledImageArrayNonUniformIndexing`); os limites e recursos do
dispositivo (1.048.576 imagens amostradas, recursos por estágio 2^32−1, alinhamento de SSBO 16, controles de float, workgroup
explícito, 8 distâncias de recorte) são os que os drivers NVIDIA dessa geração relatam, **não lidos de um log do usuário**
(hipótese). Sem os limites, `max_per_stage_*` zero faria todo array dinâmico de texturas ter um elemento e toda tabela de
texturas em buffer ser recusada ("aggregate descriptor limits"). O `RuntimeInfo` é o padrão, com o fragmento vendo todo
atributo escrito pelo estágio anterior (`previous_stage_stores.mask.set()`, como `MakeRuntimeInfo` sem programa anterior).
O que o `.env` não traz e o caso fixa: tipo de textura de um handle (`Color2D` para todos; o ambiente de task e mesh fica com o
valor de antes), classificação de ponteiro de storage (o padrão do `Environment`, "é ponteiro") e estado da transformação de
viewport (`EmptyEnvironment`, ligado: o passe de posição não age).

**Procure antes de construir: o que foi reaproveitado.** Não há carregador paralelo: o `MeshFixture` do caso de task e mesh virou
`DumpedGraphicsEnvironment` (no namespace anônimo, com o campo `texture_type`), e a leitura do código com a conferência de fase
(`LoadDumpedCode`), a leitura do `.env` (`ReadDumpEnv`) e a gravação do módulo (`KeepModule`) passaram a servir os três laços
(compute, task e mesh, e o novo). `ReportInfo` (S16.18) e `EmptyEnvironment` (`native_shader_environment.h`) servem como estavam.
O host dos laços de compute e de task e mesh **não mudou** (pedido do planejador; ver "Fora do escopo").

**Contagens (medido; uma passada sobre `docs/dumps/shaders.zip` extraído, 4.879 arquivos).**

| Estágio | Dumps | Sem `.env` | `.env` sem estágio ou cabeçalho | Com `.env` atual | Traduzidos | Emitidos | Falhas |
| --- | --- | --- | --- | --- | --- | --- | --- |
| fragmento | 527 | 64 | 8 | 455 | 454 | 454 | 1 |
| vértice | 453 | 58 | 3 | 392 | 392 | 392 | 0 |
| geometria | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| compute (antes = depois) | 152 | 34 | — | 118 com `.env` | 138 | 138 | 14 |
| task e mesh (antes = depois) | 13 | 0 | 0 | 13 | 13 | 13 | 0 |

Todos os 997 módulos emitidos passam no `spirv-val --target-env vulkan1.3 --scalar-block-layout` (medido). A sonda de S16.18
traduzia 299 fragmentos e 366 vértices com outro ambiente (sem as leituras de cbuf do `.env` e sem os handles de textura em
buffer); não decompus a diferença programa a programa.

**Falhas, por motivo.**
- **Fragmento, 1:** `0400486024dec000_30fc73a642a0053b_fs.ash translate: constant read the emulator did not make: bank 2
  offset 32`. É o fragmento da tabela de 180.225 elementos, dumpado pelo build `34b0d3c` (chegada `2026-11-13-ocarina-34b0d3c`),
  quando a tradução ainda recusava a tabela (S15.69); o `.env` tem só as seis leituras do banco 0 que aquele build fez. A
  tradução de hoje (com `18e1f214`, S15.70) segue adiante e lê palavras que o dump não guardou. **Limitação do dump, não defeito
  do tradutor** (hipótese apoiada no `.env` e em S15.70); um dump novo desse programa a fecha.
- **Compute, 14 (o mesmo antes e depois; pergunta de S16.18):** os 14 têm `.env`, mas do formato de antes de `98438f9` (S15-D34):
  sem estágio e **sem nenhuma leitura de cbuf** (verificado nos arquivos). 13 param em "constant read the emulator did not make"
  (banco 0, deslocamentos 32 a 328) e 1 (`5161ff6650a3e7dd`) no CFG, "Failed to track indirect branch", porque o desvio indireto
  depende de cbuf que o `.env` não tem. Há 22 `.env` de compute nesse formato antigo; os outros 8 traduzem porque não leem cbuf.
  Não é falta de `.env` (os 34 sem `.env` traduzem todos, com bancos zerados). Nada corrigido.
- Nenhuma falha de tradução ou emissão com cara de defeito do tradutor apareceu nos 846 programas novos.

**Parte B: caminhos silenciosos de S16.16 tomados pelos programas do zip (medido por mim; uma passada por braço;
instrumentação local, revertida antes dos commits).** Duas passadas: **(1)** o caso como está commitado; **(2)** o mesmo com
`UserHost` e `UserProfile` também nos laços de compute e de task e mesh. A tabela é a (2), a da máquina do usuário; a (1) só
difere em M-3, M-12 na emissão e no histograma (abaixo). Os 997 programas traduzidos chegaram todos à emissão nas duas passadas
(cs 138, fs 454, vs 392, ms 11, ts 2), então um zero é zero nesses programas, não estágio que não emitiu.

| Caminho | Programas que o tomam, por estágio | Ocorrências | Exemplos |
| --- | --- | --- | --- |
| M-7, deslocamento não constante descartado (amostra, dref, gradiente) | nenhum | 0 | — |
| M-7, gather PTP com deslocamentos não imediatos ignorados | nenhum | 0 | — |
| M-8, LOD implícito fora do fragmento (amostra e dref) | nenhum | 0 | — |
| M-8, idem com bias descartado | nenhum | 0 | — |
| M-9, função de leitura de atributo indexado definida | fs 1 | 1 | `1193289117fe6cd9_fs` |
| M-9, função de escrita de atributo indexado definida | nenhum | 0 | — |
| M-10, MOV com máscara diferente de 0xf e 0x1 pulado | nenhum | 0 | — |
| M-10, `VOTE` em vértice, tesselação ou geometria sem efeito | nenhum | 0 | — |
| M-4, array dinâmico de texturas clássico com teto e `UMin` | nenhum | 0 | — |
| (vizinho de M-4) tabela de texturas em buffer com `UMin` no índice (S13.43 item 1: índice além da tabela lê o último elemento) | fs 76 | 1.464 usos; a tabela tem 1.025 elementos em todos | `0445080487a73b65_fs`, `0e38d190c9986efa_fs` |
| M-12, fp32 flush e preserve no mesmo programa (nenhum modo declarado) | cs 75, fs 296, vs 147, ms 2 | 520 programas | `04e590f4ebe8b638_cs`, `0069ac014f4e5337_fs` |
| M-12, fp16 flush e preserve no mesmo programa | nenhum | 0 | — |
| M-3, programa que emite `OpControlBarrier` e escreve SSBO ou imagem | cs 31 (17 escrevem SSBO, 15 imagem; nenhum só por memória global de fallback) | 461 barreiras | `04e590f4ebe8b638_cs`, `0c1eeb602c3f8529_cs` |
| H1, `Repeat` guardado pelo contador de segurança | cs 37, fs 268, ts 1 (306 programas com laço) | 421 laços | `04e590f4ebe8b638_cs`, `053b295ce06a6a64_cs` |
| H1, laço dentro de outro laço | cs 11, fs 3, ts 1 (15 programas; profundidade máxima 2) | 18 laços internos | `053b295ce06a6a64_cs`, `2a26072fdf30aa2f_cs` |

Distribuição de H1: 691 programas sem laço, 208 com um, 87 com dois, 6 com três, 4 com quatro, 1 com cinco; a contagem de nós
`Repeat` no IR é igual à de guardas emitidas em todos os programas. Por jogo: Ocarina 987 programas (H1 303, M-3 25, M-12 516);
Kirby 6 de compute (H1 3, M-3 3, M-12 2); Mario Tennis 4 de compute (M-3 3, M-12 2). O exemplo de M-9 também tem laço aninhado.

**Item 9, histograma de tudo o que o recompilador registra na tradução e na emissão (passada 2; nível Trace fica fora, compilado
fora do build):**

| Nível, lugar, mensagem | Programas por estágio | Ocorrências |
| --- | --- | --- |
| Debug, `emit_spirv.cpp` `SetupDenormControl`: "Fp32 denorm flush and preserve on the same shader" (M-12) | cs 75, fs 296, vs 147, ms 2 | 520 |
| Info, `texture_pass.cpp` (`[BufferTexture]`, resumo das resoluções de handle) | fs 156, vs 26 | 182 |
| Warning, `emit_spirv.cpp` `NoteCentroidBuiltinLoads`: leituras centroide de builtins tomadas no centro do fragmento | fs 32 | 32 |

Nada mais: nenhum `LOG_WARNING`/`LOG_ERROR`/`LOG_CRITICAL` nem `ASSERT` nos 997 programas além desses, nem nos 15 que falham
(registros feitos antes da exceção também contam). **Passada 1 (host commitado do compute):** mais dois avisos, ambos artefatos
do host do caso, não do jogo: "Barrier within conditional control flow" (`conditional_barrier_pass.cpp`, cs 16 programas, 358
barreiras **removidas**, porque o host do compute tem `support_conditional_barrier` falso) e "Typeless image read not supported by
host" (cs 11, 71; o perfil do compute não tem `support_typeless_image_loads`). Por isso, na passada 1, M-3 dá cs 22 e 103
barreiras, e o probe de M-12 na emissão só dispara em fs e vs (o perfil do compute e do mesh não liga `support_float_controls`,
e `SetupDenormControl` nem roda); a contagem de M-12 pela `Info` é a mesma (520) nas duas.

**Método, para repetir.** Contadores locais, nunca commitados: uma função global `VibedenProbe(const char*)` definida num
`log_stub.cpp` de gravação (local) que também grava cada `FmtLogMessageImpl` por nível, arquivo, linha e texto de formato; no
teste, um objeto por programa zera o mapa antes do CFG e escreve uma linha (nome, até onde chegou, campos da `Info` e do IR,
contadores) ao sair, inclusive em falha. Pontos de contagem:
- M-7: `emit_spirv_image.cpp`, `ImageOperands::AddOffset`, ramo final quando `runtime_offset_allowed` é falso (o deslocamento
  não é imediato nem `CompositeConstruct` de imediatos); e o ramo do `LOG_WARNING` do PTP no construtor de gather.
- M-8: `EmitImageSampleImplicitLod` e `EmitImageSampleDrefImplicitLod`, ramo fora do fragmento; à parte, `has_bias` e
  `has_lod_clamp`.
- M-9: `spirv_emit_context.cpp`, `DefineAttributeMemAccess`, antes de `make_load` e de `make_store`; conferido com
  `Info::loads_indexed_attributes`/`stores_indexed_attributes` (mesmos números).
- M-10: `move_register.cpp`, ramo do "Masked Mov"; `vote.cpp`, `VOTE_vtg`.
- M-4: `texture_pass.cpp`, `TexturePass`, no `if (count > 1)` que insere o `UMin`, com a chave dizendo se é tabela em buffer,
  `cbuf.count`, `count` e `sampled_dynamic_cap`.
- M-12: `Info::uses_fp32_denorms_flush`/`preserve` (e fp16) depois da tradução; e o ramo do `LOG_DEBUG` em `SetupDenormControl`.
- M-3: `emit_spirv_barriers.cpp`, `EmitBarrier`; "escreve" é `is_written` em algum `storage_buffers_descriptors`,
  `image_descriptors` ou `image_buffer_descriptors`, ou `Info::stores_global_memory`.
- H1: `emit_spirv.cpp`, `Traverse`, nó `Repeat` com `disable_shader_loop_safety_checks` falso (o padrão do `settings.cpp` real);
  aninhamento contado na `syntax_list` (`Loop` abre, `Repeat` fecha).

**Limitações.** Corpus de um momento: 987 programas do Ocarina, 6 do Kirby e 4 do Mario Tennis, todos nativos do Switch 2;
nenhum programa do Switch 1, nenhum de geometria ou tesselação; os 122 gráficos sem `.env` e os 11 de formato antigo não
entram. Uma passada por braço (a tradução é determinística; nada a repetir). O host e o perfil são da NVIDIA por leitura do código
e por relato público dos limites, não do log do usuário. Tipo de textura fixo (`Color2D`) e `RuntimeInfo` padrão: um caminho que
dependa do formato de alvo, do tipo de atributo de vértice ou do estado de pipeline (teste de alfa, transform feedback, topologia)
não foi exercitado como no jogo. M-9 mede só se a função existe: se o índice casa com um atributo declarado é questão de execução.
M-7 e M-8 contam o que chega ao backend; um deslocamento que a tradução já tornou constante não conta (é o comportamento certo).

**Decisões locais.** Caso novo em vez de alargar o de task e mesh (a semântica da falha difere: pular contra falhar); host e perfil
da NVIDIA só no caso novo, para não mudar compute, task e mesh; `Color2D` como tipo de textura (o mesmo do ambiente de compute);
`WARN` para os pulados, porque um caso verde não mostra o `INFO`; variável de filtro nova `EDEN_NATIVE_SHADER_GFX`, como as dos
outros dois casos.

**Fora do escopo, visto e não mexido.**
- **O host do laço de compute (e do de task e mesh) não é o da máquina do usuário** (verificado, medido acima): sem
  `support_conditional_barrier` o passe remove 358 barreiras de 16 programas de compute antes da emissão; com limites de
  descritor zero, um array dinâmico de texturas teria teto 1 (nenhum programa do zip tem um, então nada mudou na medida); o
  perfil de compute não declara leitura de imagem sem formato (71 leituras avisadas). Os números de S16.18 para compute (H2a e
  H3) foram tirados com esse host; o passe de barreira troca `Barrier` por `Identity` e não cria `Undef`, então H3 não deve
  mudar (hipótese, não medida). Trocar por `UserHost`/`UserProfile` é uma linha por laço, e muda o que o caso de compute traduz:
  decisão do planejador.
- **M-8 tem uma terceira perda, não listada em S16.16** (verificado por leitura de `EmitImageSampleImplicitLod`): fora do
  fragmento, com `has_lod_clamp`, o `MinLod` recebe a mesma constante 0,0 do LOD (o construtor pega `lod` porque `has_bias` vai
  falso), e `MinLod` com `Lod` explícito não é válido em SPIR-V. Zero ocorrências no zip (o contador de `has_lod_clamp` fora do
  fragmento ficou em zero).
- **M-12 é a regra, não a exceção, nos nativos:** 520 de 997 programas misturam fp32 com e sem flush, e ficam sem modo de
  denormal declarado (o driver escolhe). Efeito visível: hipótese, sem ocorrência em jogo.

### S16.20 Achado M15: a porta "lava" e o dado do `ISBEWR` fora da proteção de registradores (planejador, 2026-11-13; verificado no código, medido no zip; nada corrigido)

**De onde veio.** O usuário corrigiu a leitura do planejador: a porta da cabana "brilha como lava" e nem existia commits
atrás; no Fritchii está certa. O histórico da referência (clone completo do fork `FermataRest/Fritchii`, `git log --grep`)
tem o commit `b328477840` (2026-11-05, `shader: shadow ISBEWR data registers (Ocarina door NaN) (#100)`), cuja mensagem
descreve o sintoma: o mesh da porta da casa do Link guardava um atributo a partir de um registrador no banco reservado, o
store lia o espelho do lowering em vez do valor nativo, "uma máscara de bits que lê como NaN; o bloom transformou a porta
num brilho branco".

**A diferença (verificado nas duas árvores).** No laço que decide `requires_shadow`, os bits 32 a 39 só são olhados em
formas de registrador e numa lista de exceções. A nossa lista tem `0xb60`, `0xb66` e `0x986`; a da `fritchii-v5.8.4` tem
também `0xb6c`, `0xf6c`, `0x987`, `0xf66`, `0x988`, **`0x927`**, `0x9a8`, `0x98e` e `0x59f` (o comentário de lá: "TEX/TLD,
os gradientes do TXD e o operando de dado dos stores, ISBEWR, o atômico global, RED e SURED"). E o nosso
`PrepareRegisterPressure` (`register_pressure.h`) não tem o caso `0x927` (lá: `operand(24); operand(32);`) nem o `0x923`.
O nosso lowering do `ISBEWR` passa `insn.Bits(32, 8)` direto para a pseudo-instrução.

**Medida no zip (sonda da sessão na branch `refactor-lowering`, revertida; `tools/native-lowering-diff/proof.sh` com um
contador no laço; 1.420 programas nativos, 12 modos).** No modo do emulador (`s1g0b1`: spills ligados, não geometria):
**10 programas nativos do Ocarina são aceitos com 17 ou 18 `ISBEWR` cada cujo registrador de dado está dentro da reserva**
(reserva em R200; dados em R233, R234, R235, R241, R244, R245, R246, R248, R250, R252, entre outros). São os arquivos
`0400486024dec000_native_115b….bin`/`115c….bin` que entraram no zip como recusados (`rejected_at_4e70`, `_5680`, `_2b0`,
`_250`) e hoje baixam. R250 a R254 são os rascunhos do lowering, R240 a R249 os rascunhos estendidos, R238 e R239 os
predicados salvos: o atributo recebe o que estiver lá. Os outros opcodes da lista que ocorrem no zip (`0x98e` 1.536 vezes,
`0xb6c` 648, `0x9a8` 256) não nomeiam registrador reservado em nenhum programa. Os 11 `_ms.ash` do zip não têm store de
registrador alto: são outros programas. Grau: medido por mim, uma passada; a prova continuou igual à base
(`2a95ec49…`), isto é, a sonda não mudou a saída.

**O que é hipótese:** que esses 10 programas sejam os da porta e que isso explique o brilho. A favor: é o mesmo sintoma,
no mesmo objeto, descrito pela referência; a porta só passou a ser desenhada depois de `3782668`.

**Pedido (porte, caminho curto de `AGENTS.md` 2; classe localizada; no `dev`):**
1. `0x927` na lista do laço e o caso em `PrepareRegisterPressure` (`operand(24); operand(32);`), mais o `0x923`
   (`operand(16); operand(24);`), citando `Frizti/Fritchii` `b328477840` e a `fritchii-v5.8.4`;
2. os outros opcodes da lista da referência que o nosso lowering aceita e que leem registrador nos bits 32 a 39: entram na
   lista só os que têm caso em `PrepareRegisterPressure` (ou ganham o caso da referência); o que ficar de fora é dito;
3. teste que falha sem a correção (um programa com `ISBEWR` de registrador reservado: o store sai de registrador baixo, com
   o prefixo de cópia); a prova do zip: só as linhas desses 10 programas mudam;
4. `CACHE_VERSION` novo no Vulkan e no OpenGL (`AGENTS.md` 11).
**Só o Windows confirma** a porta. Na branch `refactor-lowering` a mesma linha existe em `lower_to_maxwell.h`: entra no
rebase.

**Outras pistas do mesmo histórico, conferidas e descartadas ou por conferir:** `35bb53daf1` (névoa branca sólida pela
emulação de varying `noperspective` do Lichii #820): **não se aplica**, a nossa árvore não tem essa forma (as duas decoram
`NoPerspective`); `2e3044eff3` (geometria brilhante pelo Lichii #700, invalidação de upload em blocos de 32 bytes): a
referência voltou a aplicar o #700, não conferido aqui; `691c3a066f` (dobra de multiplicação por 0 e 1 para o ambiente do
céu ligar o buffer) e `8262db06fc` (storage atrás de ponteiro dinâmico e carregado): **por conferir**, são os candidatos
para a claridade de fora, junto dos 43 programas com acesso global não rastreado de S16.18. **Retirado de S15.76:** "o
Fritchii tem o mesmo defeito e o esconde": o contorno `oot_visual_workaround.h` só liga com
`EDEN_NX2_OOT_VISUAL_WORKAROUND=1`, e o usuário diz que lá a imagem está certa (as capturas arquivadas da referência
mostram o exterior com exposição normal).

#### S16.20.1 Outras duas diferenças do mesmo histórico: ambiente do céu (M16) e storage atrás de ponteiro carregado (M17) (planejador, 2026-11-13; verificado no código, nada medido nem portado)

Mesmo método de S16.20 (`git log --grep` no histórico completo da referência pelos sintomas: claridade, névoa, sombra),
agora para o que o usuário descreve fora da cabana ("parece que o cara tem sensibilidade à luz").

- **M16, `691c3a066f` (2026-11-05, parte do `f26ad432ae`, "#150").** A mensagem: o compute de ambiente do céu
  (`b76d7b3e9e93093d`, um grupo 32×32 por quadro) soma 12 floats (harmônicos esféricos do céu) num buffer pequeno que os
  materiais da cena e a névoa leem. O endereço é `IMAD.WIDE ponteiro * 1 + deslocamento`; o `XMAD` por 1 deixa
  `lo16*1 + ((hi16*1 + lo16*0) << 16)`, a propagação de constantes só dobrava `IMul32` com os dois operandos imediatos, o
  rastreio via só o deslocamento e ligava um buffer nulo: toda soma descartada, ambiente zero. A correção deles:
  `FoldIMul32` (por 0 e por 1) e `FoldHalvesRecombine`. **Aqui:** `constant_propagation_pass.cpp` continua com
  `FoldWhenAllImmediates` no `IMul32` e não tem a recomposição. Se o nosso lowering de `IMAD.WIDE` produz o mesmo padrão
  não foi conferido; o programa `b76d7b3e9e93093d` não aparece no zip com esse hash (os hashes de compute das duas
  árvores coincidem em outros casos, como o da névoa `780c0536b89fc89e`).
- **M17, `8262db06fc` (2026-11-05).** Descrito na linha M17 de S16.9. A auditoria de S16.16 (H2) já tinha anotado que a
  referência segue ponteiro lido de tabela e nós não; a mensagem do commit dá o efeito em jogo.
- **Lidos e sem diferença nossa a apontar por enquanto:** `6129793a6b` (sem upload do jogo sobre alvo de profundidade
  limpo maior que a cor; ganho de velocidade, imagem igual lá), `1f7455ca42` (menor número de camadas do framebuffer,
  Mario Tennis), `8af82558bb` (X8Z24 com componentes UNORM; a conversão X8_D24 já foi portada em `bb3a0d26`),
  `df510fbb03` (leitura de volta em rajada, velocidade). **Não conferidos contra a nossa árvore.**

**Ordem (planejador):** depois do porte de M15 (S16.20, em curso): (1) M16 como porte curto, com a medida no zip de
quantos programas mudam de descritores de storage; (2) M17 começa por classificar no zip a forma do endereço dos 2.982
acessos não rastreados (ponteiro carregado, array de cbuf com deslocamento calculado, outro) e segue para desenho curto.

#### S16.20.2 Causa raiz de M15 e o que fecha a classe (planejador, 2026-11-13; pergunta do usuário; verificado no código, nada implementado)

**Causa raiz, no código.** O lowering guarda o próprio estado em registradores altos (rascunhos, predicados salvos, banco
uniforme) e se protege de um programa nativo que use esses números com a "sombra" (`requires_shadow` e
`PrepareRegisterPressure`). O conhecimento de **quais bits de cada opcode são um registrador** existe em três lugares
escritos à mão, que precisam concordar: (1) o laço de `requires_shadow`, com as posições fixas 16, 24, 32 e 64 e, para os
bits 32 a 39, a regra "só em forma de registrador, mais uma lista de exceções"; (2) o `switch` de
`PrepareRegisterPressure`; (3) o código de cada opcode, que lê `insn.Bits(32, 8)` por conta própria. O `ISBEWR` lê um
registrador nos bits 32 a 39 em (3), e não estava em (1) nem em (2). **E o padrão de (1) para o que não conhece é
"não é registrador", que aceita calado** (o padrão 1 de S16.9).

**Causa raiz, na verificação (por que nada pegou).** Os três verificadores que existiam têm o mesmo ponto cego, cada um
declarado no próprio cabeçalho:
- `tools/native-lowering-diff/run.sh` compara só **aceitação** entre o nosso lowering e o da referência ("acceptance is
  not correctness"): os dois aceitam estes programas;
- `tools/native-ir-diff` parte do `.ash`, que **já é a saída do nosso lowering**: diferença de lowering não aparece;
- o verificador de colisão de rascunho da branch (`native_lowering/scratch_collision.h`) toma como operandos nativos "os
  campos que a conferência de sombra do próprio lowering lê": **herda a lista que estava errada**, e a pseudo-instrução do
  mesh (`0xefc0`) não está na tabela dele ("checked for nothing");
- e a paridade de formas de S16.6 deixou de fora "as linhas do `register_pressure.h` da referência que o zip não
  exercita", medindo exercício por recusa; o zip exercitava (10 programas), só que aceitos.

**O que fecha a classe "registrador nativo que cai calado no estado do lowering"** (três camadas; a primeira sozinha já
torna o defeito ruidoso):
1. **Um ponto único de leitura (por construção; branch `refactor-lowering`, corrida própria com a prova de saída
   idêntica).** Cada forma declara os seus operandos de registrador (bit, quantidade, leitura ou escrita) uma vez, na
   tabela; a conferência de sombra e o remapeamento saem dessa declaração; e o código da forma só lê registrador nativo
   por um acessor do contexto, que **recusa** se o registrador, depois da sombra, ainda está na reserva. Esquecer um
   opcode deixa de dar valor errado e passa a dar recusa com motivo.
2. **Um verificador de vazamento independente das listas (ferramenta de teste, na nuvem).** Para cada instrução aceita
   do zip e dos casos de teste, troca-se cada campo de 8 bits candidato por dois registradores reservados diferentes e
   decodificam-se as palavras Maxwell emitidas: se um operando de registrador da saída acompanha a troca, o registrador
   nativo chegou sem sombra. Não usa a lista do lowering; precisa da pseudo-instrução `0xefc0` na tabela de decodificação.
   Teria pego a porta.
3. **Uma passada de paridade de sombra contra a referência** (uma vez, sobre os 1.420 nativos): em quais instruções ela
   aplica a sombra e nós não. Com o porte de M15 trazendo a lista inteira dela, serve de conferência do porte.

**Limite, dito:** isso garante esta classe. Não garante "nenhum defeito parecido" em geral: forma baixada com semântica
errada, perfil do dispositivo e ligação de buffers são outras classes, com as suas guardas (recusa de bit desconhecido,
`native_form_bits`; recusa de estágio sem subgrupo; contadores de S16.16; M16 e M17 abertos). E o zip não tem programa
nativo do FE nem do Pokopia (M11): o verificador cobre as formas que existem nele e nos casos de teste.

**Ordem:** (2) logo depois do porte de M15, porque roda já e confere o porte; (3) junto; (1) na branch, como a próxima
corrida da reestruturação.

### S16.21 Relato: porte da proteção do registrador de dado do ISBEWR (M15) (codador; 2026-11-13; `0332423..4393817` e o commit deste relato)

```text
Item: M15 (S16.20), porte pelo caminho curto. Commits: `0332423` (lowering, teste, CACHE_VERSION) e `4393817` (só teste: host do caso oculto), mais o deste relato. Relato: `native-shader-gaps.md` S16.21.
Harnesses: ir_suite, caso novo "Native store data registers above the reserve are shadowed": 1 caso / 70 asserções (7 formas); todos os 439 casos `[native-shader]` um a um contra `29cdf14` (438): 437 passam aqui e 436 lá, os mesmos 2 morrem nas duas árvores (SIGSEGV e SIGABRT, código não ligado), mesmas contagens de asserções caso a caso; native-shader-harness run.sh: 4 casos / 104 asserções; native-mesh-harness run.sh: 12 casos / 4486 asserções.
Mutações: 3 de 3 derrubadas por asserção (sem `0x927` no laço: ISBEWR; sem `0xb6c`, `0x988`, `0x9a8` e `0x98e` no laço: TXD, STS, ATOMG, RED; sem os casos `0x923` e `0x927` na pressão: ISBERD, ISBEWR, ISBEWR address); controle sem mutação: 0 falhas.
msvc-check: 6 file(s): 5 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (base `29cdf14`).
Não compilou na nuvem: `vk_pipeline_cache.cpp` (só a sintaxe, pelo msvc-check); `gl_shader_cache.cpp` (msvc-check: not checked, falta glad).
Só o Windows confirma: a porta da cabana do Ocarina sem o brilho de "lava"; o cache de shaders em disco é refeito pela versão nova (40 no Vulkan, 19 no OpenGL).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; o lowering acrescenta cópias de sombra (prefixo e sufixo) a 175 stores de 10 programas de mesh (medido no zip).
Lacunas locais decididas: teste novo junto dos casos de sombra (depois do AST), tabela de formas com a palavra baixa como controle; `0x988` entra no caso `0x388`/`0x984` com o campo escolhido por "não é `0x984`".
Parei por: fim da entrega.
```

**O que mudou (`0332423`).** `lower_to_maxwell.h`, `LowerToMaxwellPass`, o laço de `requires_shadow`: os bits 32 a 39 passam a
ser olhados também em `0x927` (`ISBEWR`), `0xb6c` (TXD), `0x988` (STS por endereço uniforme), `0x9a8` (ATOMG) e `0x98e` (RED),
além de `0xb60`, `0xb66` e `0x986`. `register_pressure.h`, `PrepareRegisterPressure`: casos novos `0x923` (Rd 16, Ra 24),
`0x927` (Ra 24, dado 32), `0x9a8` (Rd 16, dado 32), `0x98e` (Ra 24, par pelo bit 72; dado 32, par nos tipos de 64 bits) e
`0xb6c` (Rd 16 ×2, Ra 24 ×2 ou ×3 no ARRAY_2D, gradientes 32 ×4, segundo destino 64 ×2), todos como na `fritchii-v5.8.4`; o
`0x988` entra no caso `0x388`/`0x984`, com o operando de dado em 32 (o campo agora se escolhe por "não é `0x984`", o que não
muda `0x388` nem `0x984`). O lowering do `ISBEWR` e do `ISBERD` (`case 0x923`/`0x927`, pseudo-instrução `0xefc0`) lê `insn`
depois da reescrita (o `dest` e os `insn.Bits(...)` são lidos da instrução reescrita), então o registrador emprestado é o que
chega à pseudo-instrução, e o sufixo de `PrepareRegisterPressure` devolve o quarteto emprestado (verificado no código e no
teste). `CACHE_VERSION` 39 → 40 (`vk_pipeline_cache.cpp`) e 18 → 19 (`gl_shader_cache.cpp`).

**Item 2, a lista da referência, opcode por opcode (verificado no código do `dev`):**

| Opcode | O nosso lowering aceita? | Lê registrador nos bits 32-39? | Decisão |
| --- | --- | --- | --- |
| `0xb6c` TXD | sim (`case 0xb6c`) | sim, gradientes Rb..Rb+3; a guarda própria só recusava a partir de R247, abaixo disso o alias era calado | entra, com o caso da referência (mesmo leiaute) |
| `0xf6c` TXD | não (sem `case`) | — | fica de fora |
| `0x987` | não (sem `case`) | — | fica de fora |
| `0xf66` TLD uniforme | sim (`case 0xf66`) | sim (`source_b`), mas o caso já recusa em voz alta toda fonte na reserva (`source_b >= reserved_register` no caminho compacto; no outro, `source_b == source_a + 1 < reserved_register`) | fica de fora: entrar só trocaria o motivo da recusa (e a linha da prova), sem caso na pressão da referência |
| `0x988` STS por endereço uniforme | sim (`case 0x388/0x984/0x988`) | sim, o dado; já recusava em voz alta ("native shared register vector overlaps uniform state") | entra, com o caso da referência (mesmo leiaute): passa de recusa a sombra |
| `0x9a8` ATOMG | sim (`case 0x9a8`) | sim, o dado, passado direto (alias calado) | entra, com o caso da referência |
| `0x98e` RED | sim (`case 0x98e`) | sim, o dado, passado direto (alias calado) | entra, com o caso da referência |
| `0x59f` SURED | não (sem `case`) | — | fica de fora |

**Item 1, `0x923` (ISBERD):** os bits 16 e 24 já eram olhados pelo laço, então um ISBERD com destino ou endereço na reserva era
recusado em voz alta ("native register shadowing mode", porque a pressão não tinha o caso); com o caso, é sombreado. O caminho
de geometria do ISBERD também lê o `insn` reescrito. Nenhum programa do zip muda por isso (prova abaixo).

**Procurado e reaproveitado:** o mecanismo de sombra existente (`PrepareRegisterPressure`, `NativeRegisterCopy`), os casos e a
lista da referência (`b328477840` e `fritchii-v5.8.4`, lidos no clone completo da sessão); as palavras de teste já usadas na
suíte (ISBEWR e ISBERD do teste da pseudo-instrução, RED.F32 por ponteiro uniforme `ff00798e … 0c10e704`, STS uniforme `ff007988`, TXD de arranjo `04047b6c`) e o marcador UIMAD de UR16 que
os casos de sombra do AST e do IADD3 usam; para a prova, o `hash.cpp` de `tools/native-lowering-diff` estendido numa cópia da
sessão (não commitada) para os 8 modos; para o item 4, `UserHost`/`UserProfile` do caso de S16.19.

**Prova no zip (medido, uma passada).** Os 1.420 programas nativos do zip extraído, baixados em 8 modos (spills, geometria, modo
de barreira de reserva) com o `lower_to_maxwell.h` de `29cdf14` e o deste porte, hash das palavras, dos deslocamentos de origem,
do tamanho e do buffer de textura: 11.360 linhas de cada lado, **20 diferem**, todas `OK` antes e depois: os 10 arquivos
`0400486024dec000_native_115bceaf00_rejected_at_4e70`, `115bcf8100_…_4e70`, `115bd7da00_…_5680`, `115be92400_…_5680`,
`115beeaf00_…_4e70`, `115bef8100_…_4e70`, `115bf7da00_…_5680`, `115c092400_…_5680`, `115c4f8100_…_2b0` e
`115c692400_…_250`, nos dois modos com spills e sem geometria (`s1g0b0`, `s1g0b1`). **Todas as outras 11.340 linhas são
idênticas**, recusas e motivos incluídos (10.938 aceitos dos dois lados). Os registradores de dado dos `ISBEWR` de
`115bceaf00`, nativo → emitido, antes / depois: `@4f40` R229 → R229 / R193; `@4f50` R228 → R228 / R192; `@6170` R230 →
R230 / R194; `@6220` R234 / R194; `@6250` R233 / R193; `@6270` R231 / R195; `@6290` R224 / R192; `@8380` R238 / R194;
**`@83c0` R240 / R192** (o store que a mensagem da referência cita, `8159e91e0097876a` em `0x83c0`); `@8820` R244 / R196;
`@8860` R245 / R197; `@88a0` R246 / R198; `@88e0` R247 / R199; `@8920` R248 / R196; `@8960` R241 / R197; `@89c0` R250 / R198;
`@8b60` R252 / R196 (antes, em todos, o emitido era o próprio nativo). Nos 10 programas: 17, 17, 18, 18, 17, 17, 18, 18, 17 e
18 stores assim (175); depois do porte, nenhum `ISBEWR` deles emite registrador de dado na reserva.

**Item 4 (`4393817`, só teste).** Os laços de compute e de task e mesh do caso oculto passam a traduzir com `UserHost()` e emitir
com `UserProfile()`, como o de fragmento e vértice. Medido sobre o zip, com o backend do `native-mesh-harness` (Sirit v1.0.5),
antes e depois: compute 152 programas (118 com `.env`), **as mesmas 14 falhas** (leitura de cbuf que o emulador não fez),
138 emitidos; task e mesh 13 programas, verdes, 13 emitidos (11 ms, 2 ts); fragmento 454 e vértice 392, iguais (o caso continua
com a falha única de `30fc73a642a0053b_fs`). Linhas do `EDEN_NATIVE_INFO_REPORT`: **16 mudam, todas de compute e só no campo
`instructions`** (+358 no total, as barreiras que o passe deixava de remover); os campos de H2 e H3 (`untracked_global`,
`no_low_address`, `undefined_*`) ficam iguais em todas as 997 linhas, o que confirma a hipótese de S16.19 para H3.
`OpControlBarrier` nos módulos de compute: 103 → 461. Os 997 módulos passam no `spirv-val --target-env vulkan1.3
--scalar-block-layout`. Os módulos de compute, task e mesh mudam todos (perfil), os de fragmento e vértice ficam iguais byte a byte.

**O que depende do Windows:** a porta da cabana do Ocarina (S16.20) deve aparecer sem o brilho branco ou "lava" e sem pixels NaN
na entrada; o cache de shaders em disco é descartado e refeito na primeira partida (versões novas), o que custa a recompilação
dos programas uma vez. Que esses 10 programas sejam os da porta continua hipótese (S16.20); se a porta não mudar, os stores
deles agora leem o valor nativo de qualquer forma.

**Fora do escopo, observado (verificado no código, não medido):** o laço de `requires_shadow` olha só o **primeiro** registrador
de cada campo; um operando de vários registradores que começa abaixo da reserva e entra nela (gradientes do TXD em R198..R201,
um STG ou AST de 4 componentes a partir de R198 com a reserva em R200) não dispara a sombra. Nas formas com contagem, a guarda
própria de alguns casos pega isso (`data + count > reserved_register` no STS/LDS); em outras, não conferi. Cabe no verificador
de vazamento de S16.20.2 (2). A linha M15 do quadro de S16.9 continua `aberto` (não é minha para mudar); o estado de entrega é
este relato.

### S16.22 Relato: passada de paridade de sombra contra a referência (M15, M18) (codador; 2026-11-13; `8a335a5d` e o commit deste relato)

```text
Item: S16.20.2, guarda 3 (passada de paridade de sombra), sobre M15 e M18. Commits: `8a335a5d` (ferramenta) e o deste relato. Relato: `native-shader-gaps.md` S16.22.
Harnesses: nenhum (ferramenta de investigação, não harness). Passada sobre os 1.420 nativos do zip extraído, nos dois modos de barreira, na ponta (`a073016b`, lowering igual ao de `0332423`) e em `29cdf14f`; controle negativo em `29cdf14f`: 175 instruções `ISBEWR` em 10 programas no balde (a); na ponta, 0. `drv.cpp` e `hash.cpp` passam a ler pelo `corpus.h`: saída idêntica byte a byte antes e depois (drv nas duas árvores, com e sem `LOWERING_DIFF_ALL`; hash com `-DBARRIER_NOOP_FALLBACK`).
Mutações: nenhuma (sem teste novo ou mudado); a sensibilidade da ferramenta é o controle em `29cdf14f` e 10 programas sintéticos (abaixo).
msvc-check: não rodou: nada sob `src/` mudou.
Não compilou na nuvem: nenhum.
Só o Windows confirma: nada (ferramenta).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (nenhum código do emulador).
Lacunas locais decididas: leitor comum `corpus.h`; fronteira da reserva por sonda com o `LowerToMaxwellPass` real; tabela da referência lida chamando o `PrepareRegisterPressure` dela; regra de campos do laço da referência extraída do fonte (detalhes abaixo).
Parei por: fim da entrega.
```

**O que a ferramenta faz.** `tools/native-lowering-diff/shadow_parity.sh <dump> <src da referência> [<árvore>]` compila duas unidades e
roda o binário sobre a pasta extraída, com `barrier_noop_fallback` ligado (o modo do emulador, `s1g0b1`) e desligado (`s1g0b0`); spills
ligados, sem geometria, sem armadilhas verificadas, endereço de código 0 (os três como o `drv.cpp`). Para cada programa e cada
instrução nativa:
- **o nosso comportamento, observado no resultado real** (`shadow_parity.cpp`): aceito ou recusado (deslocamento e motivo); **sombreado**
  quando a faixa de saída da instrução (`source_instruction_offsets`) começa com a palavra de prefixo do `PrepareRegisterPressure`
  (`NativeRegisterCopy` para o banco 2; nenhum outro produtor; conferido: 0 palavras dessas fora do início de uma faixa); **a fronteira
  da reserva**, que o resultado não expõe: o programa é baixado de novo pelo `LowerToMaxwellPass` real, com o piso uniforme final e o
  modo de barreira da primeira passada (o mesmo laço de `LowerToMaxwell`; conferido: a última passada sai igual ao resultado em todos os
  programas), atrás de uma instrução de sonda (opcode `0xfff`, sem caso em lista nenhuma) cujos bits 16-23 nomeiam Rk; o passe a recusa
  em 0 com "native register shadowing mode" se Rk está na reserva e com "unsupported native opcode" se não; busca binária em k. Sonda
  que responde outra coisa é contada (0 nas duas árvores). Nada do código do emulador mudou para isso;
- **o oráculo**, a tabela da referência (`fritchii-v5.8.4`, `4f5c531`): `pressure_probe.h` lê qualquer `PrepareRegisterPressure`
  chamando-o (campo 16, 24, 32 ou 64 com R200 e os outros em RZ: declarado se for reescrito; extensão = o menor c com o campo em R200-c
  ainda aceito, porque as duas implementações recusam o operando que começa abaixo da fronteira e entra nela); a regra de campos do laço
  `requires_shadow` dela (bits 16, 24 e 64 sempre; 32 nas formas de registrador e na lista dela; nada no `0x81c`) é extraída do fonte
  por `shadow_parity.py extract`, que falha se não achar o laço ou a lista. Lista lida: `0xb60 0xb66 0xb6c 0xf6c 0x986 0x987 0xf66 0x988
  0x927 0x9a8 0x98e 0x59f`. Operando do oráculo = declarado na tabela dela e olhado pelo laço dela, com **a nossa** fronteira;
- **baldes:** (a) aceito, sem sombra, operando do oráculo começando na reserva; (a2) sombreado, mas um operando do oráculo na reserva
  falta na **nossa** tabela (deduzido da nossa tabela, não observado); (b-ref) e (b-ours) aceito, sem sombra, operando que começa abaixo
  da fronteira e entra nela, pelas extensões da referência e, separadamente, pelas nossas onde a nossa tabela tem o opcode; (c) recusado
  aqui com operandos na reserva que a tabela da referência sombrearia (todos declarados, nenhum cruzando); (d) aceito, nenhuma das duas
  tabelas tem caso, e um campo candidato tem valor na reserva; (e) sombreado aqui e não lá (`e-none`: nenhum campo que o laço dela olha
  está na reserva; `e-refuse`: a tabela dela recusaria); mais `shadowed`, a lista do que sombreamos, como contexto.

**Procurado e reaproveitado:** `drv.cpp` (o mesmo `LowerToMaxwell` com os mesmos argumentos), `hash.cpp`, `run.sh` e `modes.sh` da mesma
pasta (o build `-DEGLANTINE` com o `src` da referência no caminho de inclusão, aqui numa unidade separada) e o laço de piso uniforme de
`LowerToMaxwell`. O leitor da pasta, que `drv.cpp` e `hash.cpp` repetiam, virou `corpus.h` (`ForEachNativeProgram`) e é usado pelos três;
nenhum leitor paralelo.

**Resultado na ponta (medido, uma passada por modo; 1.420 programas, todos aceitos com o fallback ligado, 1.368 sem ele; as 52 recusas
sem o fallback são as do modelo de tokens, os mesmos 52 que vão ao modo NoOp; fronteiras observadas: R220 em 1.351 programas, R200 em 38,
R184 em 16, R248 em 15; 6.952 instruções sombreadas em 18 programas nos dois modos):**

| Balde | `s1g0b1` (emulador) | `s1g0b0` | Em `29cdf14f` (`s1g0b1` e `s1g0b0`) |
| --- | --- | --- | --- |
| (a) vazamento | **0** | **0** | **`0x927` (ISBEWR): 175 instruções, 10 programas**, campo 32 (ex.: `0400486024dec000_native_115bceaf00_rejected_at_4e70.bin` @`4f40` R229, `…115bcf8100_rejected_at_4e70.bin` @`4f40` R229) |
| (a2) sombreado sem o operando na nossa tabela | 0 | 0 | 0 |
| (b-ref) cruzamento, extensões da referência | 0 | 0 | 0 |
| (b-ours) cruzamento, nossas extensões | 0 | 0 | 0 |
| (c) recusado aqui, sombreado lá | 0 | 0 | 0 |
| (d) desconhecido às duas tabelas, valor na reserva | 7.772 instruções em 1.377 programas, só no campo 32 (tabela abaixo) | 6.784 em 1.326 | iguais à ponta |
| (e) sombreado aqui, não lá | 0 | 0 | 0 |
| `shadowed` (contexto) | 6.952 em 18 programas | 6.952 em 18 | 6.777 em 18 (os 175 `ISBEWR` a menos) |

Os 10 programas do controle são exatamente os de S16.20 e S16.21 (`115bceaf00_…_4e70`, `115bcf8100_…_4e70`, `115bd7da00_…_5680`,
`115be92400_…_5680`, `115beeaf00_…_4e70`, `115bef8100_…_4e70`, `115bf7da00_…_5680`, `115c092400_…_5680`, `115c4f8100_…_2b0`,
`115c692400_…_250`), e os 175 são os stores que o porte passou a sombrear (na ponta, `0x927` aparece em `shadowed` com 175 instruções
nesses 10 programas). Para TXD, ATOMG, RED e STS a expectativa de zero se confirma na ponta; em `29cdf14f` eles também não vazam no zip
(S16.20 já dizia que os registradores desses opcodes no zip não caem na reserva).

**Balde (d) na ponta, `s1g0b1`, por opcode** (instruções / programas; dois exemplos): `0x947` 5.039 / 1.311 (`…1147ada600_rejected_at_420.bin`
@`940` valor 240; `…11482d9200_rejected_at_3c0.bin` @`b90` 224); `0x945` 1.937 / 1.018 (`…114992d600_brx_stage0.bin` @`1660` 240;
`…114992d600_rejected_at_ab0.bin` @`1660` 240); `0x949` 259 / 231 (`…114997d000_brx_stage0.bin` @`2310` 224); `0x811` 229 / 37
(`…114992d600_brx_stage0.bin` @`6520` 224); `0x890` 148 / 34 (`…11482d9200_rejected_at_3c0.bin` @`470` 253; `…115ba4c600_rejected_at_410.bin`
@`14f0` 192); `0x822` 118 / 59 (`…1151502400_brx_stage4.bin` @`1af0` 235); `0x88c` 21 / 19 (`…115ba4c600_rejected_at_410.bin` @`8a0` 240;
`…115ba71200_rejected_at_410.bin` @`820` 240); `0x892` 21 / 19 (`…115ba4c600_rejected_at_410.bin` @`6b0` 240). Soma: 7.772. Os outros
opcodes de forma imediata (`0x820`, `0x823`, `0x423`, `0x80b`, `0x80c`, `0x809`) não entram porque a tabela da referência tem caso para
eles (sem o campo 32). Todos os nomes de arquivo
começam com `0400486024dec000_native_`. **Este balde não distingue registrador de imediato.** Como o nosso laço olha os bits 16, 24 e 64
de toda instrução e recusaria sem caso na pressão, uma instrução aceita só cai aqui pelo campo 32, e todos os opcodes acima têm forma não
registrador nos bits 9-11: `0x8xx` (forma com imediato de 32 bits nos bits 32-63) e `0x94x` (desvios, deslocamento nos bits 32-63).
Leitura (hipótese, não conferida opcode por opcode no decodificador): são imediatos e deslocamentos, não registradores.

**Sensibilidade dos baldes (b), sintética (sessão, não commitada).** Dez programas de fronteira R220 copiados com um operando de vários
registradores movido para R219: o TXD (`0xb6c`, gradientes R219..R222, `…115d026000_brx_stage4.bin` @`1320`) é **aceito sem sombra nem
recusa** e cai em (b-ref) e (b-ours), o que confirma M18 para o TXD como mecanismo (o zip não tem a forma); `0x381`, `0x825` (campos 16 e
64), `0x981`, `0x984`, `0x98e` (campo 24), `0x321` e o AST (`0x322`, num teste anterior) são **recusados** pelas guardas próprias de cada
caso; `0x986` e `0x388` foram aceitos sem evento porque a instrução escolhida tinha um componente só (nenhum cruzamento). Não há programa
do zip em que (b) ocorra.

**Limites (ditos também no cabeçalho da ferramenta):** o oráculo é a tabela escrita à mão da referência, que pode estar errada ou
incompleta também; as fronteiras de reserva dos dois lowerings diferem (a da referência é 246 ou a base do banco uniforme alto, e a
pressão dela recusa fronteira acima de 246), por isso a nossa é usada dos dois lados e a tabela dela é lida com uma fronteira de sonda
(R200), independente do valor; o zip não tem programa nativo do Fire Emblem nem do Pokopia (M11): 1.385 do Ocarina, 33 do Bananza e 2 de
`040077201be50000`; das instruções de um programa recusado só a recusada é observável (o resultado é limpo); as armadilhas verificadas e o
endereço de código do emulador não entram (como no `drv.cpp`); a extensão lida pela sonda supõe que a contagem de cada caso dependa só dos
bits que não são campo de registrador (vale para as duas tabelas lidas: bits 61, 72-75 e 90).

**Decisões locais.** (1) A unidade da referência é compilada com `-DAmpere=AmpereRef`: os dois `register_pressure.h` definem o mesmo
`Shader::Ampere::PrepareRegisterPressure` inline e o ligador manteve um só para os dois chamadores na primeira passada (a primeira saída
leu a nossa tabela dos dois lados, e o controle em `29cdf14f` deu zero; foi assim que o defeito apareceu). (2) A sonda da fronteira usa o
`LowerToMaxwellPass` público em vez de reproduzir o cálculo de `register_limit`. (3) A regra de campos do laço da referência é extraída do
fonte, não copiada: muda junto se a referência mudar, e a extração falha alto se o texto mudar de forma.

**Como rodar:** `python3 -I tools/dumps/shader_zip.py extract <pasta>` e depois
`sh tools/native-lowering-diff/shadow_parity.sh <pasta> <checkout da fritchii-v5.8.4>/src` (13 s aqui); para o controle,
`git worktree add <wt> 29cdf14f` e o mesmo comando com `<wt>` no terceiro argumento. Listas por instrução em
`$SHADOW_PARITY_OUT/events_b1.txt` e `events_b0.txt` (padrão `/tmp/native-shadow-parity`).

**Fora do escopo, observado:** nada novo além do que a tabela traz. O balde (d) é grande e quase todo de imediatos; se o planejador quiser
transformá-lo em lista útil, o próximo passo é a guarda 2 de S16.20.2 (o verificador que troca o campo e decodifica a saída), que separa
registrador de imediato sem depender de tabela. A linha M18 de S16.9 não foi mexida (não é minha); a medida pedida lá é esta: zero
ocorrências no zip, mecanismo confirmado por um caso sintético de TXD.

### S16.23 Medida de M17: os descritores de storage contra a referência nos programas do zip (planejador, 2026-11-13; ferramenta existente; nada implementado)

**O que rodou.** `sh tools/native-ir-diff/run.sh <zip extraído> <src da fritchii-v5.8.4>` sobre todos os programas vs, fs e
cs com `.env` (uma execução, por mim; a ferramenta e o método são os de S15.75, que já tinha rodado este conjunto: 964
programas traduzem aqui e 963 lá, 249 idênticos, 714 diferem, **os mesmos números**). S15.75 leu o resultado atrás da
sombra do sol e deixou a diferença de storage como o item 4, "global contra storage em ~9 computes e vértices, fora do
conjunto da sombra". Esta seção conta essa diferença inteira, porque a pergunta agora é outra (folhas, grama, luz).

**Medida (linhas `ssbo` dos `.info` dos dois lados; grau: medido, uma execução, contra o Fritchii; o Lichii, que é a fonte
principal, tem o mesmo mecanismo mas não foi rodado):**

| Estágio | Programas | Descritores de storage: nós → referência | O que são os que faltam |
| --- | --- | --- | --- |
| vértice | 17 | 2 → 7 | cinco entradas a mais **com o mesmo cbuf e deslocamento** de uma que já temos (`cb0+288`) |
| fragmento | 11 e 1 | 2 → 7; 4 → 9 | idem, em `cb0+1312` |
| compute | 7; 2; 1; 1 | 5 → 10; 3 → 8; 2 → 3; 1 → 2 | idem (`cb0+256` no exemplo `19a724a6802bf148`) |
| compute | 4 | 8 → 64 | 56 entradas: 16 slots a passo de 16 bytes em `cb3+1616…1856` e em `cb4+0…528` |
| **total em que a referência liga mais** | **44** | | |
| vértice | 7 | 2 → 1 | nós ligamos `cb4+624` ou `cb5+624`, ela não |
| compute | 2 | 9 → 0; 6 → 5 | `a4a5ce9a34962bfd` (ela não declara nenhum) e `86b2790febe1814e` |

**Cruzamento com S16.18:** dos 43 programas em que o nosso tradutor deixa acesso global sem rastrear (2.982 acessos), **42
estão entre os 44** acima. Ou seja: onde nós caímos no caminho global, a referência liga um buffer.

**Leitura (hipótese forte, a confirmar no levantamento):** as cinco entradas repetidas no mesmo cbuf e deslocamento
diferem num campo que o `.info` da ferramenta não imprime, o `indirect_offset` da referência (`shader_info.h` de lá): o
ponteiro do buffer é **carregado da memória para onde o ponteiro do cbuf aponta**, em cinco deslocamentos, isto é, uma
tabela de ponteiros. As 56 entradas dos quatro computes são o outro mecanismo do mesmo commit (`8262db06fc`): um array de
ponteiros lido em deslocamento calculado, com todos os slots mapeados ligados (até 16). No nosso tradutor esses acessos
ficam no caminho global, que em execução só acha o endereço entre os buffers que o programa liga; como os buffers da
tabela não estão entre eles, a leitura dá zero (`native-shader-gaps.md` S16.16, H2 (b)). Dezessete programas de vértice
lendo zero onde deveriam ler dado por instância é compatível com "sem folhas nem grama"; doze de fragmento, com luz errada.
**Não medido:** que esses programas sejam os da folhagem; o efeito em jogo.

**Próximo passo (planejador):** levantamento do mecanismo nas duas referências e do ponto de encaixe no nosso contrato de
storage (7.9: ligação por ponteiro nativo, janelas, memo de CQ2, alcance escrito), depois desenho curto com revisão. É
classe contrato (formato do descritor, ligação no cache de buffers, backend). Pela regra de `AGENTS.md` 4 de 2026-11-13, o
desenho diz o que a referência faz e decide o que é porte e o que é solução nossa.

### S16.24 Chegada de 2026-11-13: Fire Emblem no zip e os programas de mesh da sessão do usuário (planejador, 2026-11-13; medido com as ferramentas que já existem; nada implementado)

**O que chegou** (`docs/dumps/README.md`, chegada `2026-11-13-fe-ocarina-8a93fa6`): a pasta de dump do usuário no build
`8a93fa6` e o cache de pipelines do FE (`docs/dumps/pipeline-cache/`, versão 39). O zip passou a 6.629 arquivos, 27,3 MiB.

**M15, a porta: o defeito estava vivo na sessão do usuário (medido).** Onze programas de mesh novos vieram como `.ash`,
isto é, **já baixados pelo lowering do build do usuário**, anterior ao porte. Em quatro deles
(`24f5348332181930`, `f8ecdc33b9ad28c8`, `747433b8a99f771c`, `ed667121c65c5bcb`; 21.020 a 21.576 palavras, 69 `ISBEWR`
cada) há 17 ou 18 stores cujo registrador de dado está na reserva (R214 a R245): a mesma assinatura dos 10 nativos de
S16.20. Os outros sete e os 11 antigos não têm nenhum. Continua hipótese que sejam os da porta; deixou de ser hipótese
que o jogo rodava programas de mesh com esse defeito.

**M11, Fire Emblem (medido, uma passada de cada ferramenta):**
- os 112 nativos `brx` do FE baixam todos no nosso lowering; paridade de sombra (`shadow_parity.sh`): zero vazamento,
  nenhuma instrução sombreada (o FE não usa registrador da reserva nesses programas), 737 instruções no balde que nenhuma
  tabela conhece (formas com imediato). O driver da referência recusa os 112 por falta das armadilhas de `BRX`, que a
  ferramenta não fornece: a comparação de aceitação não vale para eles;
- os 662 programas `.ash` do FE **traduzem todos** no nosso tradutor (driver do `tools/native-ir-diff`, construído antes
  de M17). No da referência traduzem 587 (os outros 75 param em "Out of bounds constant buffer binding 24", limite dela
  ou do ambiente da ferramenta, não conferido); 478 saem com IR idêntico, 109 diferem;
- descritores de storage: **em nenhum programa do FE a referência liga mais buffers que nós**; em 10 computes nós
  ligamos mais (por exemplo 16 contra 6 em `ebe1f26a052757a9`). O padrão de M17 (tabela de ponteiros) não apareceu no FE.
- **Não rodou:** a emissão SPIR-V dos programas do FE (o caso oculto; fica com a entrega de M17, que já mede o zip) e a
  política `native_form_bits` da branch sobre os nativos do FE (o motivo de o padrão ser `warn`, S16.15.1).

**O que isso muda:** a prova "idêntico no zip" e as medidas de ocorrência passam a cobrir o FE nos programas `.ash` e nos
nativos com desvio indireto. Faltam Pokopia e Bananza, e os nativos aceitos (o dump deles só existe a partir de
`8e52e87b`, mais novo que o build do usuário).

### S16.25 Rodada no build da branch `refactor-lowering` (`1c0ce82`): compila, roda igual, e o que o log diz sobre sombra, folhas e formas (planejador, 2026-11-13; partida `165754`, `docs/logs/2026-11-13-branch-1c0ce82`)

**O que é.** O usuário fixou a árvore `Pai` na ponta da branch (`1c0ce82`, MSVC 19.51.36260.0) e rodou o Ocarina na cabana
e fora dela, com `EDEN_BACK_THREAD_STATS=1`. Uma partida, sem braço de comparação no mesmo dia. Duas capturas na conversa
(sem arquivo): a cabana com a porta branca e a varanda com névoa branca. **Este build não tem as correções de hoje** (M15,
M17 e os contadores estão só no `dev`), então a imagem não testa nenhuma delas.

**Reestruturação do lowering (S16.7 a S16.15): `implementado, aguardando Windows` → validado nesta rodada, dentro do que
ela cobre.** Compilou no MSVC e rodou; a imagem é a do `dev` anterior às correções, como a prova de saída idêntica previa;
zero recusa de shader. Velocidade (medido, uma partida, janela 56 a 76 s, não estacionária): 27,5 FPS com 1.448 draws por
quadro; a partida `075604` do `dev` de `8a93fa6` deu 27,5 FPS com 1.816 draws por quadro em outra janela, então **não é
comparação de custo** (cena e dia diferentes). Não foi demonstrada regressão; o A/B do lowering novo contra o antigo fica
devido antes do `main`.

**`native_form_bits` (M11, S16.15.1).** A linha `[Policy] effective` mostra `native_form_bits=warn (origin: default)`, e
**o log não tem nenhum aviso de bit fora da forma** em toda a partida do Ocarina (cabana e exterior). É o primeiro dado de
jogo para a política; vale para o Ocarina, falta o FE, o Pokopia e o Bananza rodando.

**Sombra: o contador conhecido continua alto.** A linha `Back thread tables and ranges` conta `null views of buffer-backed
records (S13.47): aspect is not depth` a **3.327 e 3.507 por segundo** (zero no último relatório, já no menu). É o
descritor de comparação de profundidade da tabela em `CB0+0x520` (a "tabela de sombra das luzes locais" de S15.75)
recebendo view nula. Os nove avisos distintos mostram, no elemento 0, índices de textura 12726, 14416, 30737 e 31149 com
formatos de cor variados e tamanhos como 256×256, 512×512, 427×240, 213×120, 64×36, 30×16 e 16×8. **Leitura (hipótese):**
tamanhos de cadeia de redução de pós-processamento, não de mapa de sombra; o índice lido da tabela pode estar apontando
para a entrada errada. A regra `TextureHeaderIndex` da referência não explica (os índices não são múltiplos de 32 e não
há aviso de índice além do pool). Para S15.75 isso reforça olhar a diferença de descritor já medida: nos 76 fragmentos
nós declaramos a tabela (`count 1025`, `shl 0`) e a referência declara uma textura só (`count 1`, `shl 4`), e o usuário
diz que lá a sombra está certa (2026-11-13), o que derruba a ressalva de S15.75 de que "o interior mais escuro da
referência pode não ser sombra certa".

**Folhas (M17).** O aviso de acesso global não rastreado chega a "programs in this game: 64" e cita programas da lista de
S16.23 (`86af85ebd2bf213b`, `f9954eea6b00f6d6`, `a7d07428bcd5818f`, `699a995b68f9dd47`, `11807e9f7cb0fada`,
`bf970a13b111c380`): **os programas de M17 rodam na sessão do usuário.** `Native storage bindings`: nenhum binding nulo,
nenhum corte.

**Outros números do log, para quem for atrás de velocidade:** o memo de binds de uniform erra 3,2 a 3,6 vezes por draw
contra 0,4 acertos (`uniform binds hits 0.42, misses 3.24`); a frente espera a trás 62% do segundo na janela da cabana.
281 `Unmapped Device ReadBlock` e 155 `Patch topology not used with tessellation`.

**Pendências de Windows que esta rodada fecha:** nenhuma das de `windows-pending.md` (são todas de commits do `dev`).


### S16.26 Relato: rebase da branch refactor-lowering sobre o dev (codador; 2026-11-13; `a062f145..034049ba` e o commit deste relato)

```text
Item: S16.7 (integração da branch `refactor-lowering` ao `dev`). Commits: `a062f145..034049ba` (os 51 da branch, reescritos sobre o `dev`, mesma ordem, assuntos, rótulos e mensagens) e o deste relato (52 sobre `ea4fd6d4`). Relato: `native-shader-gaps.md` S16.26.
Harnesses: prova do lowering contra o `dev` (abaixo): 1.600 programas × 12 modos = 19.200 linhas, idênticas nos dois modos de `native_form_bits`, e idênticas também em cada um dos 51 commits; ir_suite `native_shader.cpp` caso a caso, ponta contra `daa290cd`: 462 casos dos dois lados, 459 passam nos dois, os mesmos 3 morrem nos dois (2 SIGSEGV, 1 SIGABRT, código não ligado), contagens de asserções iguais salvo nos 6 casos que M14 ampliou; caso de M15 "Native store data registers above the reserve are shadowed" 1 caso / 70 asserções nos dois; native-shader-harness run.sh: 4 casos / 104 asserções; native_lowering/form_bits.cpp 19 casos / 502 asserções; native_lowering/scratch_collision.cpp 3 casos / 27 asserções; policy-harness run.sh: 50 casos / 538 asserções em cada ordem, cenários isolados verdes.
Mutações: policy-harness mutants.sh 69 de 69 derrubadas por asserção (as 64 da branch, com as 5 de `native_form_bits` agora no índice 8, e as 5 de `native_table_pointers`), linha de base 0/52; M15 na ponta: sem `0x927` no laço de `requires_shadow`, o caso de M15 cai (1 asserção de 63); native-shader-harness mutants.sh não roda como está (abaixo), com o cabeçalho apontado para `lowering/memory.h` numa cópia da sessão: 6 de 6 derrubadas, controle 0/4.
msvc-check: 30 file(s): 30 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `daa290cd`).
Não compilou na nuvem: `video_core/shader_environment.cpp` (só a sintaxe, pelo msvc-check); do lado do `dev`, nada novo deste rebase (M15 e M17 já compilaram no build de `daa290cd`).
Só o Windows confirma: que a árvore compila no MSVC com a reestruturação, M15 e M17 juntos, e mostra a mesma imagem do build de `daa290cd`.
Custo esperado: nenhum além do que o `dev` já tem; o lowering produz palavra a palavra o mesmo que o `dev` no zip.
Lacunas locais decididas: um só leitor de pasta (`corpus.h`) também para `hash.cpp`, `scratch_check.cpp` e `probe_corpus.h`; `native_form_bits` no índice 8 do registro, depois de `native_table_pointers`.
Parei por: fim da entrega.
```

**O que foi feito.** `git rebase daa290cd` da branch (`1c0ce822`, 51 commits sobre `23d0131d`), commit a commit, sem esmagar, tirar nem reordenar,
com os conflitos abaixo. Durante a verificação o `dev` andou três commits só de docs (`8e70b2f7`, `48add838`, `ea4fd6d4`: `handoff-planner.md`,
`windows-pending.md`, `docs/logs/`), sem nenhum arquivo em comum com a branch e com `src` e `tools` idênticos aos de `daa290cd`; para o avanço
continuar direto, a branch foi rebaseada de novo sobre `ea4fd6d4`, sem conflito, e conferi que cada um dos 52 commits tem as árvores `src` e
`tools` iguais às da primeira passada (as medidas abaixo valem para os dois). A
`origin/refactor-lowering` continua em `1c0ce822`; nada foi enviado. A branch local agora tem o `dev` como ancestral (`git merge-base
--is-ancestor ea4fd6d4 refactor-lowering`), então o `dev` avança até ela com `--ff-only`. Mapa dos commits que mudaram por conflito: `a3fb8a73` →
`a062f145`, `72293ddb` → `1eb2575a`, `821d261b` → `c5bfbf05`, `b365ba59` → `6ade2c82`; os outros 47 aplicaram sem conflito.

**Conflitos e como ficaram:**

| Commit (novo) | Arquivo | `dev` tinha | A branch tinha | Ficou |
| --- | --- | --- | --- | --- |
| `a062f145` | `tools/native-lowering-diff/hash.cpp` | o `hash.cpp` antigo lendo a pasta pelo `corpus.h` (`ForEachNativeProgram`, S16.22) | o resumo do `LoweredProgram` inteiro em 12 modos (S16-D1), com o próprio `Read` e o próprio laço de diretório | o `hash.cpp` da branch, com o `Read` e o laço trocados pelo `ForEachNativeProgram`; o modo `LEGACY_WORDS` (o do `modes.sh`) passa a ler só os `*_native_*.bin`, como o `hash.cpp` do `dev` já lia. Saída: a da branch (prova abaixo) |
| `a062f145`, `1eb2575a`, `c5bfbf05` | `docs/code-index.md`, `tools/README.md` | as linhas de `corpus.h` e `shadow_parity.*` (S16.22) | `proof.sh`, `scratch_check.cpp`, `bitprobe.*`, `isa_bits.*`, `probe_corpus.h` | as duas: a lista de arquivos de `native-lowering-diff` é a união; a frase de `shadow_parity.sh` antes das da branch; a linha de `corpus.h` passa a citar `scratch_check.cpp` e `probe_corpus.h` |
| `1eb2575a` (sem conflito textual) | `tools/native-lowering-diff/scratch_check.cpp` | — | um terceiro leitor de pasta (`Read` + `directory_iterator`) | lê pelo `ForEachNativeProgram`; a ordem de visita não importa (as colisões ficam num mapa por nome) |
| `c5bfbf05` (sem conflito textual) | `tools/native-lowering-diff/probe_corpus.h` | — | `LoadCorpus` com leitor próprio, deduplicando por conteúdo e endereço | `LoadCorpus` junta os arquivos pelo `ForEachNativeProgram`, ordena pelo nome e deduplica como antes (chave = bytes + endereço; todos os 1.600 arquivos do zip têm tamanho múltiplo de 16, então os bytes são os mesmos). **Verificado:** `isa_bits` com o `probe_corpus.h` antigo e com o novo, sobre o mesmo `src` e o zip novo: saída idêntica byte a byte (1.145.130 bytes) |
| `6ade2c82` | `src/core/policy_registry.h` | `native_table_pointers` (M17) como entrada 7 (`kEntries` de 8) | `native_form_bits` como entrada 7 | as duas: `kEntries` de 9, `native_table_pointers` no índice 7 e `native_form_bits` no 8; `Snapshot` com `native_table_pointers_bind` e depois `native_form_bits_warn`; projeção `selected[8]` para `form_bits_warn`. A linha `[Policy] effective` termina com `native_table_pointers`, depois `native_form_bits` |
| `6ade2c82` | `src/tests/common/policy.cpp` | o caso de `native_table_pointers` e o rabo `table_pointers_default` das linhas efetivas | o caso de `native_form_bits` e o rabo `form_bits_default` | os dois casos; o rabo é `table_pointers_default` seguido de `form_bits_default`; cada caso confere os outros **oito** padrões (antes "sete"); `kEntries[8]` para `native_form_bits` |
| `6ade2c82` | `tools/policy-harness/mutants.py` | 5 mutações de `native_table_pointers` (`selected[7]`) | 5 de `native_form_bits` (`selected[7]`) | as 10; as de `native_form_bits` com o padrão `selected[8]` |
| `6ade2c82` | `docs/env-switches.md` | `native_table_pointers=bind/off` e a linha dele | `native_form_bits=warn/refuse` e a linha dele | as duas linhas e os dois modos na lista |
| `6ade2c82` | `tools/native-lowering-diff/hash.cpp` | (o leitor de `a062f145`) | a leitura dos argumentos `refuse`/`warn` e `report` antes do laço | os argumentos antes do `ForEachNativeProgram` |

**M15 (sem conflito textual, conferido).** O laço de `requires_shadow` da branch continuou em `lower_to_maxwell.h` e o git aplicou a mudança de
`03324236` sobre ele: na ponta, `lower_to_maxwell.h` tem a lista do `dev` (`0xb60`, `0xb66`, `0xb6c`, `0x986`, `0x988`, `0x927`, `0x9a8`, `0x98e`) e
o comentário dele; `register_pressure.h` é o do `dev` (`git diff daa290cd` vazio). O caso de M15 passa e cai sem `0x927` (acima). O lowering do
`ISBEWR` na branch (`lowering/attribute.h`) lê `ctx.insn`, a instrução já reescrita, como o `case 0x927` do `dev`.

**Prova (medido, uma passada por braço).** Zip extraído de novo (`python3 -I tools/dumps/shader_zip.py extract`, rodado em `/home/user/Vibeden`):
6.629 arquivos, **1.600 nativos** (Ocarina 1.453, FE 112, Bananza 33, `040077201be50000` 2). **Base do `dev`:** o `hash.cpp` de `a062f145` (o
resumo dos 12 membros de `LoweredProgram` em 12 modos, lendo pelo `corpus.h`, a mesma assinatura de `LowerToMaxwell` do `dev`) compilado contra o
`src` de `daa290cd` (tirado por `git archive`), saída ordenada: 19.200 linhas, 18.668 aceitas, sha256 `32f99bcf…efe16e`. **Ponta:**
`proof.sh` (o `hash.cpp` da ponta, que resume os mesmos 12 membros da mesma forma e lê pelo mesmo `corpus.h`), com `LOWERING_FORM_BITS=refuse` e
com `warn`: os dois **iguais à base** (mesmo sha256). Com `LOWERING_REPORT=1` em `warn`: `form_bit_anomalies` e `form_bit_notes` zero nas 19.200
linhas. **Por commit:** o `hash.cpp` de cada um dos 51 commits, compilado contra o `src` daquele commit, dá a mesma saída da base em todos (o
padrão das ferramentas é `refuse`; os commits da corrida E, de antes da política, também). **Sensibilidade:** o mesmo `hash.cpp` contra o `src` de
`23d0131d` (sem M15) difere em 30 linhas, os 10 programas de M15 nos modos `s1g0b0`, `s1g0b1` e `s1g0bN`: a prova vê M15. Nenhuma linha
diferente; nada foi ajustado.

**Item 3, o que o zip novo diz das guardas da branch (medido):**

| Jogo | Nativos | `native_form_bits=refuse`: recusados por bit fora da forma ou da tabela ISA | Verificador de colisão de rascunho | `shadow_parity.sh` (`s1g0b1`) |
| --- | --- | --- | --- | --- |
| Ocarina `0400486024dec000` | 1.453 | 0 | 0 | vazamento (a) 0; sombreadas 6.952 instruções em 18 programas (175 `ISBEWR` em 10); (d) 8.057 instruções em 1.427 programas |
| FE `04007ef01f8ae000` | 112 | **0** (M11: nenhum aviso em `warn`, nenhuma recusa em `refuse`) | **770 em 12 programas, só com spills desligados** (abaixo) | (a) 0; nenhuma sombreada; (d) 737 em 77 (`0x947` 420, `0x945` 260, `0x944` 27, `0x949` 24, `0x950` 5, `0x882` 1) |
| Bananza `040074a01bf12000` | 33 | 0 | 0 | (a) 0; (d) 44 em 17 |
| `040077201be50000` | 2 | 0 | 0 | (a) 0 |

- **`native_form_bits`:** a prova acima já responde: em `refuse` a saída é a do `dev` em todo modo, e nenhuma recusa tem os motivos da
  conferência ("not known for", "not modelled", "not canonical"). `isa_bits.sh` sobre o zip (`s1g1b1,s1g1bN`): nenhum opcode com bit fora da
  tabela; sem linha na tabela só o `0x80d` (CSMTEST) em 2 programas de `040077201be50000`, já conhecido. Para M11 isso cobre os 112 nativos `brx`
  do FE no zip, não os aceitos sem desvio indireto, que o dump do usuário ainda não traz (S16.24).
- **`shadow_parity.sh`** com a referência `fritchii-v5.8.4` (`docs/reference/…/tree.tar.xz`), na ponta: os dois modos, 1.600 programas (1.600
  aceitos com o fallback, 1.548 sem), fronteiras R220 em 1.507, R248 em 39, R200 em 38, R184 em 16; baldes (a), (a2), (b-ref), (b-ours), (c),
  (e-none), (e-refuse) **zero**; (d) 8.838 instruções em 1.521 programas com o fallback, 7.850 em 1.470 sem, todas no campo 32 de opcodes de forma
  imediata ou de desvio (`0x947`, `0x945`, `0x949`, `0x811`, `0x890`, `0x822`, `0x944`, `0x88c`, `0x892`, `0x950`, `0x882`; os três últimos
  novos, do FE). Como no `dev`.
- **Verificador de colisão (`scratch_check.cpp`):** 1.600 programas, 6.290 lowerings aceitos conferidos; **770 colisões**, todas do mesmo tipo:
  `unreserved-scratch-written` no `TEX` (`0xb60`), por `MOV_cbuf` em R248 (386) e `MOV_reg` em R249 (384), nos modos `s0g0` e `s0g1` (spills
  desligados, o modo dos testes, não o do emulador), em 12 nativos do FE (`1904c55b00`, `1904f5fb00`, `1904f64500`, `1905ab3000`, `1905ab8e00`,
  `1905ac2100`, `1905ac8d00`, `1905acec00`, `1905ad4e00`, `1905b06f00`, `1905b0ec00`, `194223df00`, todos `_brx_stage4`), e em **todas** o
  registrador nativo não é lido depois (`unused-after`). É o defeito deduzido 1 de S16.8 (formas de textura escrevem em `ExtendedScratch6`..`9`
  conferindo só os próprios operandos; sem spills a reserva começa acima de R249), que passa a ter ocorrência no zip, só no modo sem spills e sem
  valor vivo destruído nessas instruções. Nos modos com spills (os do emulador) o verificador não acusa nada. A saída do lowering é a do `dev`,
  então o mesmo vale para o `dev`. Não mexi (não é desta entrega; vai para S16.9, com o planejador). Com a lista de M15 copiada também para o
  `NativeOperands` do verificador (numa cópia da sessão), a saída é idêntica.

**Verificação (contagens acima, no bloco).** Os 462 casos de `native_shader.cpp` rodaram um a um nos dois binários (`ir_suite.sh` da ponta e de
`daa290cd`, a árvore do `dev` tirada por `git archive`), três por vez: mesmo resultado caso a caso; diferem só as contagens de asserções de 6 casos
(`Native 64-bit float conversion…`, `Native cancellation refuses…`, `Native mipmap queries reject…`, `Native partial gathers respect…`,
`Native texture gathers preserve…`, `Native uniform bit reverse…`), todas maiores na ponta, que são os casos ampliados em M14 (S16.15). Os que
morrem nos dois: `Depth-stencil descriptors ignore the unused blue and alpha component types` (SIGSEGV), `Native storage pointer classifications
survive shader cache serialization` (SIGSEGV), `Compute ballot reduction retains dynamic predicates and requires a 32-lane subgroup` (SIGABRT).
`python3 -I tools/code-index/code_index.py --check`: 258 arquivos, 294 caminhos, 0 problemas.

**`native-shader-harness/mutants.sh` não roda como está (achado, preexistente, não corrigido).** Sai com "EXECUTOR ERROR: ignore-type: pattern
found 0 times": as mutações miram `lower_to_maxwell.h`, e o RED saiu dele em `4dca86f8` (`[PURE MOVE]` … `lowering/memory.h`); além disso a
mutação `uniform-path-unmasked` procura `(red_flags & ~0xffU) == 0x0c10e100`, que **já não existe no `dev`** (lá é `~(0xffU | 0x03800000U)`), então
no `dev` o script também para. Numa cópia da sessão, com o cabeçalho em `lowering/memory.h` e os dois padrões de máscara ajustados
(`ctx.insn.words[2]`), as 6 mutações caem, cada uma por 1 dos 4 casos `[red-type]`. Consertar o `mutants.py` é decisão do planejador (uma linha de
cabeçalho e dois padrões).

**Não compila na nuvem:** `video_core/shader_environment.cpp` (msvc-check: checked), o único arquivo de `video_core` que a branch muda. Do
`dev`, M15, M17 fase 1 e os contadores de S16.17 já compilaram no MSVC no build do usuário de `daa290cd` (`handoff-planner.md`, rodada de
2026-11-13, sem log); o que nunca compilou junto é a reestruturação (compilada só em `1c0ce822`, S16.25) com eles.

**O que o próximo build do usuário precisa mostrar** (depois de o `dev` avançar até esta ponta): que compila no MSVC; a linha `[Policy] effective`
terminando em `native_table_pointers=bind` e depois `native_form_bits=warn`; no Ocarina, a mesma imagem do build de `daa290cd` (porta da cabana
certa, a folhagem que M17 fase 1 trouxe), zero recusa de shader e nenhum aviso `native_form_bits`; se houver partida do FE, também nenhum aviso
`native_form_bits` (a primeira do jogo com a política). O cache de shaders em disco não muda de versão (41 no Vulkan, 19 no OpenGL): a saída do
lowering é a mesma do `dev`, então o cache feito no build de `daa290cd` serve. Não é medida de custo da reestruturação (o A/B do lowering novo
contra o antigo continua devido antes do `main`, S16.25).

**Fora do escopo, observado:**
- o verificador de colisão (`scratch_collision.h`, `NativeOperands`) ainda tem a lista de campos de antes de M15 (`0xb60`, `0xb66`, `0x986`); no zip
  isso não muda nada (medido acima), mas ele deixou de espelhar o laço do lowering, que é o que o cabeçalho dele diz fazer (S16.20.2 já apontava
  que ele herda a lista);
- as 770 colisões do FE no modo sem spills (acima);
- o `mutants.sh` do native-shader-harness parado no `dev` e na branch (acima).

### S16.27 Integração: a branch `refactor-lowering` entrou no `dev`; o que ficou aberto dela (planejador, 2026-11-13)

**Feito.** O `dev` avançou por `--ff-only` de `ea4fd6d4` até `49390092`: os 51 commits da reestruturação do lowering
(`a062f145..034049ba`, S16.7 a S16.15) mais o relato do rebase (S16.26). A partir daqui há uma linha só; a branch
`refactor-lowering` passa a ser o branch de trabalho do codador, criado do `dev` a cada entrega.

**O que o planejador conferiu antes de avançar:** que o `dev` era ancestral da ponta; `git range-diff` da branch antiga
contra a nova: 46 commits idênticos e 5 diferentes, que são os quatro com conflito do relato mais `e5a3d4d3`, onde a
única diferença é a linha do laço de `requires_shadow` já com a lista de M15 (contexto do `dev`); que a ponta tem a lista e
o comentário de M15 nesse laço e que `register_pressure.h` é o do `dev`. A prova (saída idêntica à do `dev` nos 1.600
nativos do zip, 12 modos, nos dois modos de `native_form_bits`, com o controle contra `23d0131d` diferindo nas 30 linhas
de M15) e os harnesses são relato de S16.26, não repetidos.

**Estado:** a reestruturação compilou e rodou sozinha (`1c0ce82`, S16.25); M15 e M17 fase 1 compilaram e rodaram sem ela
(`daa290cd`). **Os dois juntos nunca compilaram no MSVC**: é o que o próximo build do usuário faz pela primeira vez
(`msvc-check` sobre os 30 arquivos: 0 achados). A versão do cache de shaders não muda (41).

**Aberto, do relato do rebase:**
- `tools/native-shader-harness/mutants.sh` **não roda** como está, já antes do rebase: os padrões apontam para
  `lower_to_maxwell.h` e o código foi para `lowering/memory.h`; um dos padrões já não existia nem no `dev` antigo. Um
  harness de mutação que para é rede furada (`AGENTS.md` 5.3): conserto pedido junto da próxima corrida;
- o `NativeOperands` do verificador de colisão continua com a lista de operandos de antes de M15 (a saída no zip não
  muda, mas ele deixou de espelhar o laço); some com os registradores declarados (S16.20.2, guarda 1);
- M1 ganhou ocorrência no zip com o FE (linha M1 de S16.9).

**Respondido por S16.26:** M11 para o FE nos nativos que existem: nenhum dos 112 `brx` do FE é recusado com
`native_form_bits=refuse` nem gera aviso em `warn`. Junto com o log do Ocarina sem aviso (S16.25), o que falta para o
padrão passar a `refuse` (S16.15.1) são os nativos aceitos do FE e uma partida dele.


### S16.28 Relato: corrida G, operandos de registrador declarados e o verificador de vazamento (codador; 2026-11-13; `92423518..dc4b0b52` e o commit deste relato)

```text
Item: S16.20.2 guardas 1 e 2 (M15, M18), mais o conserto do mutants.sh (S16.27). Commits: `92423518..dc4b0b52` (22 commits) e o deste relato, sobre o `dev` `395f6980`. Relato: `native-shader-gaps.md` S16.28.
Harnesses: prova do lowering (proof.sh) em cada um dos 22 commits, nos dois modos de native_form_bits: 1.600 nativos × 12 modos = 19.200 linhas, todas iguais à base de `c513f452` (sha256 32f99bcf…efe16e); a mesma digestão sobre os 4.621 programas que os casos de native_shader.cpp baixam (55.452 linhas): igual à de `c513f452` até o commit de texture_fetch, que muda 348 linhas só no motivo da recusa (abaixo), e igual a essa nova base depois; ir_suite native_shader.cpp caso a caso contra `c513f452`: 462 casos dos dois lados, 459 passam, os mesmos 3 caem, contagens de asserções idênticas caso a caso; native_lowering/register_operands.cpp 9 casos / 269 asserções (novo); scratch_collision.cpp 4 casos / 35 asserções; form_bits.cpp 19 casos / 502 asserções; native-shader-harness run.sh 4 casos / 104 asserções; shadow_parity.sh na ponta: baldes (a), (a2), (b-ref), (b-ours), (c), (e) zero, linhas iguais às de `c513f452`; leak_check.sh na ponta: zero vazamento no zip e nos programas dos testes.
Mutações: native-shader-harness mutants.sh 6 de 6 derrubadas por asserção, controle 0 de 4; register_operands.cpp 9 mutações temporárias, todas derrubam (detalhe abaixo); scratch_collision.cpp 2 de 2.
msvc-check: 24 file(s): 24 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `c513f452`).
Não compilou na nuvem: nenhum arquivo novo dessa classe; o lowering é só cabeçalho e compila na nuvem; o build do MSVC é a primeira compilação real no Windows.
Só o Windows confirma: que compila no MSVC; nenhuma mudança de imagem esperada (nenhum programa do zip muda).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; o lowering roda uma vez por programa e passa a fazer, por instrução, uma busca linear na declaração (até 4 operandos) na decisão de sombra e em cada leitura de registrador.
Lacunas locais decididas: declarações nas famílias (HandlerEntry::registers) e operands.h; Shadow::Refuse para todo opcode que não estava no switch; contagem 1 nos registradores de textura; Context::Reg adia a recusa; ctx.dest fica fora do acessor; captura dos programas dos testes por inclusão forçada; CACHE_VERSION não sobe (detalhes abaixo).
Parei por: fim da entrega.
```

**O que mudou, por commit** (rótulos de S16.7; toda mensagem diz o que muda, quando age, o que não muda, como foi verificado e o sintoma):

| Commit | Rótulo | O quê |
| --- | --- | --- |
| `92423518` | tools | verificador de vazamento (`leak_check.cpp`, `leak_check.sh`), captura dos programas dos testes (`leak_tests.sh`, `leak_capture.h`) |
| `4cf4b0bc` | `[CLEANUP]` | `lowering/operands.h`: a declaração (`RegisterOperand`: bit, contagem ou função de contagem, leitura ou escrita, vetor ou uniforme mapeado; `Registers`: operandos e `Shadow::Borrow`/`Refuse`); `HandlerEntry::registers`; `RequiresShadow` e `PrepareRegisterPressure` derivados dela; o `switch` e a lista de exceções somem (as declarações são os casos do `switch`, um a um, mais TEX e TLD em 32) |
| `c7f7d9a9` | `[CLEANUP]` | `Context::Reg(bit)`, o acessor checado; declarações dos 10 opcodes uniformes remapeados (uniforme mapeado); o driver confere o erro adiado também no `Outcome::Finished` |
| `c44b1a83`, `17ed11b5`, `ee7b8b7f`, `bddd62b6`, `83a4ca9f`, `edbb0f2d`, `21dade14` | `[CLEANUP]` | famílias shift; bits, move e uniform; integer; multiply; predicate; float; half |
| `8960967f` | `[FIX]` | warp: o registrador de lane do SHFL `0x589` em 32 deixa de ser lido da reserva |
| `48313568`, `ce816eec`, `a4a0abd0` | `[CLEANUP]` | attribute; memory; matrix |
| `8dd1c4a0` | `[FIX]` | texture_sample: `0xf60` passa a ter o Rb em 32 inspecionado pela decisão de sombra (só o motivo da recusa muda) |
| `358b87ca` | `[FIX]` | texture_fetch: o dado do SUST `0xb9b` em 32 deixa de ser lido da reserva; TLD4 e as formas de handle uniforme mudam só o motivo |
| `081e028b` | `[CLEANUP]` | control_branch e control_scope; com ele toda forma declara |
| `278e27e7` | `[CLEANUP]` | `Context::Operand` e `HalfSourceOf` leem por `Reg`; forma sem declaração não compila (`dispatch.h`) |
| `bb368c9d` | `[FIX]` | M18: a decisão de sombra e o acessor olham o intervalo inteiro de um operando de vários registradores |
| `74609b41` | tests | o verificador de colisão tira os operandos nativos da declaração (`NativeOperands` some como lista) e aprende o `0xefc0` |
| `6094884a` | tools | `native-shader-harness/mutants.sh` roda de novo, contra `lowering/memory.h` |
| `dc4b0b52` | tools | o verificador de vazamento segue a troca também em saídas de tamanhos diferentes |

**Guarda 1, como ficou (verificado no código).** Cada `HandlerEntry` das 16 famílias declara os seus operandos de registrador (`NoRegisters` quando a forma só nomeia registradores uniformes que ela mesma mapeia); `dispatch.h` junta por opcode cru (`RegistersOf`) e **recusa compilar** uma entrada sem declaração; os 10 opcodes remapeados recebem as declarações do remapeamento (uniforme mapeado: dentro da reserva por construção, sem conferência contra ela). Daí saem: a decisão de sombra (`RequiresShadow`: os campos presumidos 16, 24, 64 e o 32 da forma de registrador, mantidos para todo opcode, mais todo operando vetorial declarado, no intervalo inteiro desde M18), a reescrita de `PrepareRegisterPressure` (os operandos declarados das formas `Shadow::Borrow`; a sobrecarga de dois argumentos em `dispatch.h` recusa o resto, como o `default` do `switch` fazia) e o acessor `Context::Reg`, que recusa com motivo um campo que o opcode não declarou ("native register field at N not declared for opcode 0x…") e um operando declarado que ainda chega à reserva ("… inside the lowering's reserve …"). **Famílias migradas: todas** (shift, uniform, bits, integer, multiply, predicate, float, half, warp, attribute, memory, matrix, texture_sample, texture_fetch, control_branch, control_scope) e os ajudantes compartilhados (`Operand`, `HalfSourceOf`). **Nenhuma ficou para trás.** O que continua lendo `insn.Bits(…, 8)` nas famílias, conferido um a um: conferências de forma de que um campo é zero ou RZ (ALD/AST 24, IPA 32, LEPC, VOTE, IABS, F2F, TMML 32 e 64, TXQ sem vínculo 64…); campos de registrador **uniforme** mapeados por `UniformRegister`; o índice de atributo do IPA (64, que não é registrador); e a análise de instruções vizinhas (`flow.h` `WritesLink`, o elo do CALL em `control_scope.h`, o idioma do USEL). **Limite dito:** `ctx.dest` continua posto pelo driver a partir do campo 16 e não passa pelo acessor; o campo 16 é presumido para todo opcode, então um destino na reserva continua sombreado ou recusado antes da forma, mas um destino não declarado não é recusado por `Reg`.

**Mudanças de comportamento (os `[FIX]`), todas sem linha do zip mudando:**
- SHFL `0x589` (`8960967f`): o registrador de lane em 32 nunca era olhado (opcode fora da forma de registrador e fora da lista) e ia ao SHFL Maxwell como estava. Agora é declarado e inspecionado; na reserva, recusa ("native register shadowing mode", ou "uses lowering scratch registers" sem spills; escolhi `Shadow::Refuse`, não `Borrow`: a forma não foi provada sobre registradores emprestados).
- SUST `0xb9b` (`358b87ca`): o dado em 32 (4 registradores com RGBA, 1 com R) ia ao SUST Maxwell como estava. Mesmo tratamento.
- TLD4 `0xb63`, `0xf63`, `0xf66` e TEX `0xf60` (`358b87ca`, `8dd1c4a0`): o 32 já era recusado pelas guardas próprias; agora a recusa vem antes, da decisão de sombra. Só o motivo muda: nos programas dos testes, 348 linhas de 29 programas de TLD4 passam de "native texture gather mode" a "native register shadowing mode" (174, com spills) e "native program uses lowering scratch registers" (174, sem); nenhuma linha aceita muda; os casos de `native_shader.cpp` só conferem o motivo na mutação de dimensão, que não muda (`ir_suite` caso a caso igual).
- M18 (`bb368c9d`): operando de vários registradores que começa abaixo da reserva e entra nela (gradientes do TXD, dado de 64/128 bits, pares) é recusado. Para manter honestos os rótulos `[CLEANUP]`, o acessor do commit `c7f7d9a9` olha só o primeiro registrador, como a decisão de sombra de então; `bb368c9d` leva os dois ao intervalo inteiro (a história foi refeita localmente antes da entrega para isso).
- `CACHE_VERSION` não sobe em nenhum deles, como nas correções só de recusa das corridas E e F: nenhum programa conhecido muda.

**Testes novos, com as mutações (todas desfeitas):** `register_operands.cpp`, 9 casos / 269 asserções: o acessor (devolve o declarado; recusa campo não declarado — sem a conferência o caso cai por ponteiro nulo; recusa registrador na reserva — sem ela 2 asserções caem; guarda a primeira recusa — com a última, 1 cai); o mapeado uniforme do remapeado; SHFL (sem o 32 declarado e lido cru, 4 de 23 caem); `0xf60` (sem a declaração, 1 cai, motivo antigo); SUST (sem o 32, 4 de 31 caem); M18 com um TXD num programa que usa o banco uniforme, gradientes dois registradores abaixo da reserva (com a decisão de sombra no primeiro registrador o caso cai pelo motivo, porque o acessor ainda recusa; com os dois no primeiro registrador o TXD é aceito e 2 asserções caem); "toda forma declara" (232 formas; sem a conferência do `dispatch.h` e com uma entrada sem declaração, 1 cai). `scratch_collision.cpp` ganha 1 caso (com a lista antiga de `NativeOperands`, 1 cai; com o efeito antigo do ISBE, 1 cai).

**Guarda 2, o verificador (`tools/native-lowering-diff/leak_check.sh`; método e limites no cabeçalho de `leak_check.cpp`).** Por modo, por programa distinto do zip (conteúdo e endereço), por codificação distinta de instrução aceita (bits 0 a 104): cada campo de 8 bits em 16, 24, 32, 40, 48, 56, 64, 72, 80 e 88 é trocado por dois registradores da reserva do programa (o primeiro e o segundo acima dele), o programa é baixado de novo com cada um e as palavras Maxwell da instrução são decodificadas com a tabela do verificador de colisão (`EffectOf`); um operando que acompanha a troca (A+k num, B+k no outro), sem sombra nem recusa, é vazamento. Não usa a declaração nem a tabela da referência; baixa em `native_form_bits=warn` (o padrão do emulador, para a recusa da forma não esconder o que a forma lê). `leak_tests.sh` roda o mesmo sobre os programas que os casos de um arquivo de teste baixam, capturados por `leak_capture.h` (forçado com `-include` e `-DLowerToMaxwell=LowerToMaxwellCaptured` só no build da ferramenta; um processo por caso). Tempo: cerca de 4 minutos por modo no zip, em 4 núcleos.

| Árvore | Ocarina (1.453 nativos) | FE (112) | Bananza (33) | `040077201be50000` (2) | Programas dos testes (4.621) |
| --- | --- | --- | --- | --- | --- |
| `c513f452`-igual (`4cf4b0bc`, saída idêntica), `s1g0b1` e `s1g1b1` | SHFL `0x589` campo 32: 32 codificações em 13 programas; SUST `0xb9b` campo 32: 2 codificações em 2 programas | SUST `0xb9b` campo 32: 1 codificação | 0 | 0 | SHFL 1 codificação, SUST 4 (nos dois modos com spills); SHFL 1 sem spills (`s0g0b0`) |
| ponta | 0 | 0 | 0 | 0 | 0 nos três modos |

Exemplos da base: `0400486024dec000_native_114992d600_brx_stage0.bin` @`17f0` `[17107589 00001f14 000e0000]` (SHFL, reserva R220); `…1147ada600_rejected_at_420.bin` @`c00` `[00007b9b a0001604 00100f00]` e `04007ef01f8ae000_native_19a5ee5000_brx_stage0.bin` @`5be0` (SUST). Nenhum desses programas tem registrador da reserva nesses campos (balde (d) de S16.22): vazamento possível, não ocorrido no zip.

**Controle negativo (mutação numa cópia da árvore da ponta, desfeita):** (1) só tirando o `Src(32)` da declaração do `0x927`: nada vaza; os 42 programas do zip com `ISBEWR` passam a ser **recusados** com "native register field at 32 not declared for opcode 0x927" (216 linhas que eram aceitas): é a guarda 1 funcionando, recusa ruidosa em vez de registrador errado. (2) tirando a declaração **e** voltando a ler o campo cru (o estado de antes da guarda 1): a prova muda exatamente nas 30 linhas dos 10 programas de M15 (`s1g0b0`, `s1g0b1`, `s1g0bN`), e o verificador, só com o campo 32, acusa `0x927` em 761 codificações de 18 programas no zip inteiro e, sobre a pasta só com os 10 programas de M15, 130 codificações de `ISBEWR` (as que os 10 arquivos têm, deduplicadas nas duas variantes de conteúdo), todas pelo dado do `ISBE_nx2`; na ponta, a mesma pasta dá zero.

**O que o verificador não vê (medido na ponta, zip, dois modos):** 7,5 milhões de trocas; 2,29 M limpas, 2,62 M recusadas (quase todas pela conferência de forma: o campo trocado cai em bits que a forma não modela), 1,45 M sombreadas, 0 com reserva movida. **89.613 trocas dão saídas de tamanhos diferentes** (quase todas em `FADD` `0x221`, `0x621`, `0x421`, um campo por codificação; depois `0x223`, `0x220`, `0xa23`, `0x808`): o último commit as confere por conjunto de registradores nomeados (A+k só na saída A e B+k só na B, nenhum dos dois na saída sem troca), que acusa vazamento mas pode perder um registrador que também aparece na saída original. Nenhuma palavra emitida é desconhecida da tabela de decodificação (`EffectOf`) no zip nem nos testes: as codificações que ela não conhece não são emitidas por nenhum programa (contagem zero). Imediato que caísse em posição de registrador numa palavra conhecida apareceria como vazamento falso: nenhum apareceu. Um registrador que só chega a uma palavra de efeito desconhecido não seria visto. Só instruções de programas aceitos, um campo por vez, os modos dados.

**Item 4 (`74609b41`).** O verificador de colisão tira os operandos e destinos nativos da declaração (`NativeRegisters`), e o `ISBE_nx2` passa a ler o dado na escrita. Sobre o zip (`scratch_check.cpp`) a saída é idêntica antes e depois: as mesmas 770 colisões de M1 (TEX escrevendo R248/R249 em 12 programas do FE, só sem spills, valor nativo não usado depois).

**`mutants.sh` (`6094884a`).** Cabeçalho em `lowering/memory.h`, padrões dos dois caminhos mascarados atualizados (`~(0xffU | 0x03800000U)` e `ctx.insn.words[2]`). Controles do executor: 10 classificados; controle sem mutação 0 de 4; as 6 mutações aplicadas, compiladas e derrubadas (ignore-type por 2 casos, as outras por 1).

**Procurado e reaproveitado:** `probe_corpus.h` (programas distintos e modos), `corpus.h`, a tabela de decodificação de `scratch_collision.h`, os objetos do `ir_suite.sh` (para capturar e para rodar os casos), `proof.sh` e `hash.cpp` (também sobre a pasta de programas capturados, que virou uma segunda prova), `shadow_parity.sh` como conferência. Nada paralelo: `NativeOperands` do verificador de colisão some como lista própria.

**Decisões locais:** (1) a declaração mora em cada família, no `HandlerEntry`, ao lado das formas declaradas; os tipos em `lowering/operands.h`, incluído por `register_pressure.h`. (2) Todo opcode que não estava no `switch` declara `Shadow::Refuse` (comportamento de antes: registrador na reserva recusado); emprestar registradores para mais formas é decisão do planejador. (3) Os registradores de textura (coordenadas, destinos) entram com contagem 1: as formas mantêm as guardas próprias de números fixos (S16.9 M1). (4) `Context::Reg` adia a recusa como `Materialize` faz e devolve RZ; a forma segue, o epílogo recusa; uma forma que termina o passo (`Finished`) agora também confere o erro adiado. (5) `ctx.dest` fica como está (acima). (6) Os programas dos testes viram uma segunda prova de saída (`proof.sh` sobre a pasta capturada; base de `c513f452` sha256 `3d9d4603…202f33`, e depois de `358b87ca` `5680de03…d69588`). (7) Cada commit de código foi provado de novo depois do rebase final, um a um.

**Fora do escopo, observado:** a contagem de "recusado" do verificador é dominada pela conferência de forma (`native_form_bits`), o que é bom sinal da estrição dela; as 770 colisões de M1 continuam (não mexi); a regra de `CACHE_VERSION` para correções só de recusa (que não sobe aqui nem nas corridas E e F) deixaria um programa já guardado no cache com o registrador vazado até o cache ser refeito: nenhum programa conhecido está nesse caso, mas a regra merece ser dita pelo planejador.

### S16.29 Leitura do planejador sobre a corrida G e integração (planejador, 2026-11-13)

**Integrado.** O `dev` avançou por `--ff-only` até `9c6c3673` (os 23 commits de S16.28) e ganhou em seguida a versão nova
do cache de shaders (42 no Vulkan, 21 no OpenGL), commit mecânico do planejador.

**O que li antes de avançar** (o resto é relato de S16.28, não repetido): a ancestralidade; `lowering/operands.h` inteiro
(a declaração, `RequiresShadow` com os campos presumidos 16, 24, 64 e o 32 em forma de registrador **mais** o intervalo
inteiro de todo operando declarado); `Context::Reg` (`lowering/context.h`: recusa adiada para campo não declarado e para
registrador de operando vetorial ainda na reserva, devolvendo RZ); as declarações de `0x923` e `0x927`
(`lowering/attribute.h`, com `Shadow::Borrow`).

**O que a corrida achou além do pedido (relato; confere com o desenho):** dois vazamentos da mesma classe da porta que a
lista da referência **não** tinha: o registrador de lane do `SHFL` (`0x589`, campo 32) e o dado do `SUST` (`0xb9b`, campo
32) eram lidos crus. O verificador os acusava na árvore de antes (32 codificações de `SHFL` em 13 programas do Ocarina,
`SUST` em 2 do Ocarina e 1 do FE) como **possíveis**: nenhum programa do zip tem de fato registrador da reserva nesses
campos, então nenhuma saída mudou. Agora são recusa com motivo. É o primeiro achado do método nosso (verificador
independente das listas) que nem a tabela do Lichii nem a do Fritchii pegariam.

**Decisão do planejador sobre o cache (diverge do relato):** o codador não subiu o `CACHE_VERSION` nos três `[FIX]`, pelo
precedente das correções só de recusa. Subi (`AGENTS.md` 11): o cache guarda o programa depois do lowering, e "nenhum
programa conhecido" não é "nenhum programa". Custo: o cache de shaders se refaz uma vez no próximo build.

**Limites que ficam, ditos em S16.28:** `ctx.dest` não passa pelo acessor (o campo 16 é presumido para todo opcode, então
um destino na reserva continua sombreado ou recusado antes do handler); os opcodes que não estavam no `switch` antigo
declaram `Shadow::Refuse` (recusam registrador na reserva em vez de emprestar: escolha conservadora, vira item se um jogo
bater nela); o verificador testa um campo por vez e não vê instruções de programas recusados.

**Estado:** a reestruturação com os operandos declarados nunca compilou no MSVC; o lowering é só cabeçalho e o
`msvc-check` deu 0 achados em 24 arquivos (relato). O próximo build do usuário é a primeira compilação.


### S16.30 Relato: porte de M16, as dobras de IMul32 por 0 e 1 e a recomposição das metades (codador; 2026-11-13; `ce0fdb49` e o commit deste relato)

```text
Item: M16 (S16.9, S16.20.1). Commits: `9236b2df..ce0fdb49` (1 commit) e o deste relato. Relato: `native-shader-gaps.md` S16.30.
Harnesses: ir_suite native_shader.cpp caso a caso contra `9236b2df`: 466 casos na ponta, 462 na base; os 462 comuns com saída idêntica caso a caso (459 verdes, os mesmos 3 caem nos dois lados: 2 SIGSEGV, 1 SIGABRT), os 4 novos [fold-multiply] verdes, 4 casos / 19 asserções; zip com [.native-shader-captured], EDEN_NATIVE_INFO_REPORT e EDEN_NATIVE_SPIRV_CHECK com o backend ligado (objetos do native-mesh-harness; seus 12 casos / 4.486 asserções verdes): 1.686 programas traduzidos e emitidos nos dois lados, as mesmas 14 falhas de compute; spirv-val (vulkan1.3, scalar block layout) nos 1.686 módulos: o mesmo 1 inválido nos dois lados; native-ir-diff contra o Fritchii `4f5c531` nos 507 programas que mudam.
Mutações: 5 de 5 derrubadas por asserção (detalhe abaixo); controle sem mutação: os 4 casos verdes.
msvc-check: 4 file(s): 3 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (base `9236b2df`).
Não compilou na nuvem: `gl_shader_cache.cpp` (sem glad; `not checked`); `vk_pipeline_cache.cpp` só pela análise de sintaxe do msvc-check.
Só o Windows confirma: que compila no MSVC; o efeito em imagem no Ocarina (ambiente do céu, materiais e névoa fora da cabana); que a cache de pipelines antiga é descartada pela versão (Vulkan 43, OpenGL 22).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; a propagação de constantes roda uma vez por programa e ganha duas conferências por IMul32 e uma por IAdd32 de 32 bits; os programas que mudam ficam menores (abaixo).
Lacunas locais decididas: guarda de pseudo-operação no IMul32 (não está na referência); a recomposição compara os dois valores depois de `Resolve`; os testes moram no fim de `native_shader.cpp`, com a tag [fold-multiply].
Parei por: fim da entrega.
```

**O que mudou (`ce0fdb49`, verificado no código).** Em `ir_opt/constant_propagation_pass.cpp`: `FoldIMul32` (o `case IR::Opcode::IMul32` deixa de ser só `FoldWhenAllImmediates`) dobra o produto por um imediato 0 em 0 e por 1 no outro operando, nas duas ordens; `FoldHalvesRecombine`, chamada no começo do ramo de 32 bits de `FoldAdd`, troca `(BitFieldUExtract(a, 16, 16) << 16) + BitFieldUExtract(a, 0, 16)`, nas duas ordens dos operandos, por `a`. Os dois são identidades exatas da aritmética de 32 bits sem sinal. **Porte próprio** de `Frizti/Fritchii` `691c3a066f`; o Lichii (cópia `xDarkWindx/xLichx`, `nx2` em `87d84d5`) tem o mesmo código, sem diferença entre as duas. Comparado com a referência: (1) o `IMul32` com usuário de flag (`GetZeroFromOp` e afins) fica como está; hoje nenhum tradutor pendura pseudo-operação num `IMul32` (o `XMAD.CC` lança exceção antes), então é guarda, não mudança de resultado; a soma já era protegida por `FoldAdd` (`HasAssociatedPseudoOperation`); (2) a mesma forma de comparação dos operandos (`Resolve`); a ordem dos dois operandos da soma é coberta pelos dois lados, como na referência. **As nossas dobras de XMAD** (`FoldXmadMultiply`, `FoldXmadMultiplyAdd`) não cobrem o caso: as duas procuram a sequência de dois ou três `IMul32` com fator não imediato e reconstroem `a * b`; nenhuma reduz um produto por 0 ou 1, e o padrão das metades só aparece depois que os produtos por 0 e 1 somem. `CACHE_VERSION` sobe para 43 (Vulkan) e 22 (OpenGL) no mesmo commit.

**Testes novos (`native_shader.cpp`, tag `[fold-multiply]`, 4 casos / 19 asserções), contra o `ConstantPropagationPass` e o `GlobalMemoryToStorageBufferPass` reais:** (1) produto por 0 e por 1 nas duas ordens; por 2 nas duas ordens fica; dois imediatos continuam dobrando; (2) as metades nas duas ordens viram o valor; ficam: metades de dois valores diferentes, deslocamento 8, a metade alta duas vezes, metade baixa de 15 bits, metade alta com sinal; (3) a sequência inteira do `XMAD` por 1 (`lo16*1 + ((hi16*1 + lo16*0) << 16)`) volta ao valor; (4) a forma da referência: `XMAD` por 1 de um ponteiro de `c0`, mais um deslocamento de `c1[0]` que o ambiente não aceita como ponteiro, num `GlobalAtomicIAdd32`: a ponta rastreia o ponteiro, sem acesso não rastreado, um descritor, e o atômico vira `StorageAtomicIAdd32`. **Mutações (temporárias, desfeitas, arquivo conferido igual depois):** sem a dobra por 0 e 1: 3 casos caem (1, 3, 4); sem a recomposição: 3 caem (2, 3, 4); a recomposição só numa ordem: 3 caem; sem a conferência de que as duas metades são do mesmo valor: 1 cai (2); só a dobra por 0: 3 caem. O caso 4 cai, em toda mutação que o alcança, na primeira asserção (`untracked_global_accesses == 0`): sem as dobras o acesso não é rastreado.

**O zip, antes e depois (método).** Extração nova (`shader_zip.py extract`, 6.629 arquivos); `ir_suite.sh` com `NATIVE_IR_TEST=native_shader_captured.cpp`, os três casos de `[.native-shader-captured]`, `EDEN_NATIVE_INFO_REPORT`, `EDEN_NATIVE_SPIRV_CHECK` e `EDEN_NATIVE_SPIRV_OUT`, sobre a árvore `9236b2df` e sobre a ponta, com os mesmos objetos do backend. **Instrumentação temporária, só nos dois builds de medida e nunca commitada:** a linha do `ReportInfo` ganhou a lista dos descritores de storage (banco, deslocamento, `indirect_offset`, escrito) e o IR de cada programa (`IR::DumpProgram`), comparado depois de tirar endereços e renumerar os valores. O ambiente de fixture aceita **toda** palavra alinhada de constant buffer como ponteiro (`IsCbufStorageBufferPointer` padrão), diferente do emulador, que só aceita palavra cujo valor de 64 bits está mapeado (`GenericEnvironment::IsCbufStorageBufferPointer`); por isso as duas compute que mudam de descritor foram rodadas de novo com uma classificação parecida com a do emulador (par de palavras gravado no `.env` abaixo de 1 MiB não é ponteiro; palavra não gravada é aceita).

**O zip, resultado (medido).** IR e módulo mudam juntos em todos os programas (nenhum muda um sem o outro):

| Jogo | Estágio | Traduzidos | Mudam |
| --- | --- | --- | --- |
| Ocarina (`0400486024dec000`) | compute | 129 | 79 |
| | fragmento | 463 | 285 |
| | vértice | 398 | 30 |
| | mesh | 22 | 22 |
| | task | 2 | 1 |
| Fire Emblem (`04007ef01f8ae000`) | compute | 50 | 13 |
| | fragmento | 326 | 65 |
| | vértice | 286 | 3 |
| `040077201be50000` | compute | 6 | 5 |
| `0400d4201c6ea000` | compute | 4 | 4 |
| **Total** | | **1.686** | **507** |

Nos 507, a soma das instruções que somem: 17.705 `IMul32`, 17.744 `IAdd32`, 21.938 `BitFieldUExtract`, 4.262 `ShiftLeftLogical32` (contadas no IR depois dos passes). Falhas de tradução e de emissão: as mesmas 14 compute do Ocarina dos dois lados (13 por "constant read the emulator did not make", 1 por desvio indireto não rastreado; lista igual linha a linha). `spirv-val`: o mesmo módulo inválido dos dois lados (`04007ef01f8ae000_2cc7874b7b861059_fs`, `PrimitiveId` sem a capacidade `Geometry`; anterior a esta entrega). Contagens de acessos não rastreados e de valores indefinidos: nenhuma muda no ambiente da fixture.

**Os que mudam de descritores de storage (3 programas, todos compute do Ocarina):**

| Programa | Antes | Depois | O que é |
| --- | --- | --- | --- |
| `b8f58972561fa477` (grupo 32×32, `c1[0] = 0x30`) | `1:0` (escrito) | `0:32` e `1:0` (os dois escritos; 12 atômicos globais com limites em tempo de execução) | **é o programa da referência** (`b76d7b3e9e93093d` lá: grupo 32×32, ponteiro em `c0+0x20`, deslocamento `0x30` em `c1[0]`, 12 somas atômicas de float). Antes, a palavra do deslocamento era o único candidato e virava o buffer. Com a classificação parecida com a do emulador: **antes, os 12 `GlobalAtomicAddF32` ficam não rastreados e sem descritor; depois, 12 `StorageAtomicAddF32` sobre `c0+0x20`**, um descritor só |
| `5bb08b77bba6d1d1` (`c1[0] = 0x16c`) | `0:336` (escrito), `1:0` | `0:192`, `0:336` (escrito), `1:0` | um ponteiro (`c0+0xc0`) aparece ao lado da palavra do deslocamento. Com a classificação parecida com a do emulador: antes 3 `LoadGlobal32` não rastreados; depois 3 `LoadStorage32` sobre `c0+0xc0` |
| `44925dc027e17733` (sem `.env`) | `0:336` (escrito), `1:0` | `0:192`, `0:336` (escrito), `1:0` | a mesma forma do anterior; sem o ambiente os bancos leem zero, então não serve de evidência do valor |

Nos três o ponteiro **entra ao lado** da palavra do deslocamento no ambiente da fixture (que aceita as duas) e **a substitui** na classificação parecida com a do emulador. **O programa da referência está no zip**, com outro hash (`b8f58972561fa477`): o hash da referência e o nosso diferem para esse programa (hipótese: a nossa chave de programa nativo depende do lowering, `NATIVE_TRANSLATOR_SALT`). Que no emulador o deslocamento `0x30` é recusado como ponteiro e o acesso fica sem buffer antes da correção é **hipótese** tirada do código de `GenericEnvironment::IsCbufStorageBufferPointer` (endereço `0x30` não mapeado), não medida; o efeito em imagem só o Windows mostra.

**Contra a referência (`tools/native-ir-diff/run.sh`, Fritchii `4f5c531`, que contém `691c3a066f`), sobre os 507 programas que mudam:** 480 traduzem dos nossos dois lados e 418 na referência (61 recusas dela por banco de constantes 24, 27 sem `.env`, 1 por 76 storages). **Antes: 0 idênticos, 418 diferentes; depois: 74 idênticos, 344 diferentes.** Grupos de diferença de 3.053 para 2.938; nas linhas que os representam, `IMul32` de 166 para 7, `BitFieldUExtract` de 205 para 10, `ShiftLeftLogical32` de 57 para 0. Descritores diferentes da referência: de 150 para 148 programas; os dois que passam a bater são `b8f58972561fa477` e `5bb08b77bba6d1d1`; nenhum programa deixa de bater. O que continua diferente nos 344 é de outros itens (índice de textura `UMin32`/contagem 1025, conversão de U32 para F32 de 24 bits, flags de atributo, storage com limites em tempo de execução).

**Procurado e reaproveitado:** `StoreExtentProgram`/`StoreExtentEnvironment` e `EmptyEnvironment` (casos de rastreio), o padrão de `FoldIndexExpression` (um bloco em volta do passe real), `native_shader_captured.cpp` com `ReportInfo`, os objetos do backend do `native-mesh-harness`, `native-ir-diff`. Nada novo no repositório além dos 4 casos.

**Fora do escopo, observado:** (1) o `.env` dos dumps não grava a classificação de ponteiro de storage do emulador, então o caso oculto aceita qualquer palavra como ponteiro e mostra "ponteiro e deslocamento" onde o emulador mostraria só o ponteiro; gravar `storage_pointer_types` no `.env` deixaria a medida fiel (a pedir ao planejador); (2) com a cache de pipelines em disco, um programa guardado antes desta mudança e retraduzido consultaria classificações que a cache não tem (`FileEnvironment::IsCbufStorageBufferPointer` lança "Uncached storage pointer classification"): a subida da versão evita isso; (3) o módulo inválido `04007ef01f8ae000_2cc7874b7b861059_fs` (`PrimitiveId` em fragmento sem `Geometry` no perfil do usuário) é anterior e não foi tocado.

### S16.31 Leitura do planejador sobre M16 e integração (planejador, 2026-11-13)

**Integrado:** o `dev` avançou por `--ff-only` até os dois commits de S16.30 (`ce0fdb49`, as dobras e o cache 43/22, e o
relato).

**O que li:** o diff de `constant_propagation_pass.cpp` inteiro. As duas dobras são identidades exatas em aritmética sem
sinal de 32 bits (produto por 0 ou por 1; metade alta recolocada mais metade baixa do mesmo valor, conferido por
`Resolve()` dos dois lados), iguais às do Lichii e do Fritchii, com uma guarda a mais (produto com usuários de flag fica).
O resto é relato de S16.30.

**O que a medida no zip acrescenta ao que se sabia (S16.20.1):** a referência chama o programa de `b76d7b3e9e93093d`; no
nosso zip ele é `b8f58972561fa477`, e é o primeiro da lista de acessos não rastreados do log `165754` ("12 global accesses
of program b8f58972561fa477"): **na sessão do usuário as 12 somas atômicas do ambiente do céu iam para o caminho global**,
onde só acham o endereço entre os buffers ligados, e o buffer certo não estava ligado. Depois da dobra, o rastreio acha o
ponteiro. Que isso mude a cor e a claridade de fora da cabana é o que a referência relata para ela (rochas e sombras menos
amarelas; a névoa de fora "não muda"); aqui é hipótese até a rodada.

**Limite da medida:** o ambiente dos dumps não guarda a classificação de ponteiro que o emulador faz; no caso oculto toda
palavra de cbuf vale como ponteiro, então o ponteiro novo aparece **ao lado** da palavra de deslocamento. Com a regra
aproximada do codador (par abaixo de 1 MiB não é ponteiro) ele a **substitui**. Guardar a classificação no `.env` tornaria
a medida fiel: fica como pedido de ferramenta.

**Custo:** 507 programas mudam de código (menos instruções: os produtos por 0 e 1 somem). Não há medida de velocidade;
não se espera custo (hipótese).

### S16.32 Sombra e oclusão: o que o levantamento de 2026-11-13 derruba e o que sobra (planejador; relato de subagente de leitura, pontos-chave conferidos por citação de arquivo, nada implementado)

**Retirado de S16.25 e de S15.75 (item 1 das "diferenças de valor"):**
- "a referência cai numa textura só" nos 76 fragmentos da tabela de `CB0+0x520`. **Ela liga a view nula e o sampler nulo.**
  O `shl 4, count 1` do descritor dela é um acidente do rastreio (a máscara de alinhamento da base do storage lida como
  campo do handle), e uma regra ligada por padrão (`d603d98bb3`, 2026-11-08, `HandleIsStoragePointer` em
  `video_core/shader_handle_program.h` do Fritchii e do Lichii) troca o handle por nulo quando a palavra do cbuf é um
  ponteiro de storage do mesmo programa. O Lichii tem ainda uma forma de tabela de 64 elementos, que é a nossa de 1.025
  em menor; se os 76 programas passam por ela lá não foi rodado.
- "o índice lido da tabela pode estar apontando para a entrada errada". Os índices dos avisos (12726, 14416, 30737, 31149)
  são ids válidos de alvos transitórios: o mesmo índice resolve para imagens diferentes ao longo da partida, e nenhuma
  leitura pelas regras das referências (`TextureHeaderIndex`, outro corte de bits) dá índice pequeno. O "elemento 0" do
  aviso é um zero literal do caminho de tabela compacta (`pipeline_helper.h`), não o elemento que o shader usa; e o
  contador de ~3.400/s conta pares distintos por montagem do descritor, não os elementos indexados.
- **Consequência:** a tabela de sombra das luzes locais **não explica** a diferença de sombra contra a referência (nos dois
  lados a amostra recebe view nula, ou quase). A sombra do sol, que sai igual nos dois tradutores (S15.75), continua sem
  causa achada: o que sobra é o conteúdo do mapa ou a imagem que chega ao descritor, isto é, a captura de quadro.

**Oclusão e renderização condicional: sem lacuna achada.** As quatro correções da referência (`f26ad432ae`, `5b89a3daf4`,
`5df8c96da7`, a diferença do `xFritchx`) têm equivalente aqui por mecanismo próprio: o contador é pausado e não zerado na
submissão; não há limite por tamanho que descarte contagem (os pacotes de 256 passos carregam o valor); a leitura de
memória de macro descarrega o cache de queries e espera as cercas pendentes. No log `165754`, os contadores de
`Sample segments` não mostram perda (reinícios ≈ reports: é o próprio jogo zerando antes de cada query; drenagens por
anel cheio em zero). O "37%" de S16.25 é `condition false` sobre os draws desenhados; sobre todos os fins de draw são 25 a
30%. **Não há evidência de falso errado**, e também não há como ver as palavras que a macro leu (a referência tem um
rastro para isso, nós não).
- **Achado lateral, deduzido, herdado do yuzu:** no caminho de CPU do modo `Conditional` o teste é
  `initial_sequence != 0 && initial_mode != 0` (`maxwell_3d.cpp`, `ProcessQueryCondition`); com contagem de 64 bits abaixo
  de 2^32 a palavra alta é zero e o teste dá falso. Na NVIDIA com `VK_EXT_conditional_rendering` esse ramo não roda.
  A referência tem as mesmas linhas. Sem ocorrência demonstrada.

**O que isso muda na fila:** para o que falta da folhagem, o suspeito que fica é a **fase 2 de M17** (os computes de
culling com array de ponteiros; o histórico da referência liga a folhagem a eles e a três correções vizinhas: 64 buffers
por estágio, ponteiro carregado que compete com o par do cbuf, reconstrução do pipeline quando um ponteiro nulo passa a
existir). Para a sombra do sol, nenhuma mudança de código está justificada sem a captura.

**Experimentos baratos que o levantamento aponta, sem código novo (ficam em `windows-pending.md`, sem pressa):**
`EDEN_TEXTURE_TABLE_STATS=1` separa o `condition false` avaliado na CPU do resolvido no host; no Fritchii,
`EDEN_NX2_EXP21=0` diz se a regra da view nula é o que dá a imagem certa lá.


### S16.33 Relato: host e perfil do caso oculto pelas máquinas reais, e o leitor do cache de pipelines (codador, 2026-11-13; `b0d607ab..01ac4f15` e o commit deste relato)

```text
Item: S16.33 (pedido do planejador: parte A, host e perfil das máquinas do usuário no caso oculto; parte B, leitor do cache de pipelines). Commits: `b0d607ab..01ac4f15` (3 commits) e o deste relato. Relato: `native-shader-gaps.md` S16.33.
Harnesses: ir_suite (NATIVE_IR_TEST=native_shader_captured.cpp, backend ligado) '[shader-dump-env],[.host-facts]': 2 casos / 63 asserções; native-shader-harness run.sh: 4 casos / 104 asserções; native-mesh-harness run.sh (para os objetos do backend): 12 casos / 4.486 asserções, spirv-val 15 módulos válidos; caso oculto no zip inteiro em três braços (abaixo) mais o braço da base `b0d607ab`; spirv-val nos módulos de cada braço; testes Python: test_host_profile.py ok, test_pipeline_cache.py ok; host_profile.py check: 2 perfis, 0 problemas; code_index --check: 0 problemas.
Mutações: host_profile 8 de 8 derrubadas por asserção; pipeline_cache 12 de 12 derrubadas (11 por asserção, 1 pela exceção da ferramenta, dita abaixo); réplica C++ pelo caso [.host-facts]: 11 de 11 derrubadas (uma primeira escolha de mutação sobreviveu e virou asserção nova, abaixo); controles sem mutação: verdes.
msvc-check: 1 file(s): 1 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (base `b0d607ab`).
Não compilou na nuvem: nenhum (só arquivo de teste e ferramentas; o caso entra no tests.exe, primeira compilação MSVC no build do usuário).
Só o Windows confirma: nada desta entrega pede jogo (teste e ferramentas).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: abaixo, "Decisões locais".
Parei por: fim da entrega.
```

**O que mudou (verificado no código).**
- `a1cbe5fc`: `tools/host-profile/host_profile.py` (`facts`, `update`, `check`) e os dois `docs/reference/host-*/host-facts.txt`.
  Um `chave valor` por linha, ordenado, com cabeçalho que diz a origem e o `sha256` do `.json.xz`; chaves no nome da
  estrutura do Vulkan (`VkPhysicalDeviceVulkan12Properties.driverID`, `VkPhysicalDeviceProperties.limits.<…>`,
  `extension.<nome>`); listas de flags viram máscara com os valores de `vulkan_core.h` (versão 345); fato que o perfil não
  tem sai `missing`; extensão ausente sai `false` (é fato da lista de extensões). Flag desconhecida, tipo errado e arquivo
  que não é perfil do `vulkaninfo` param a ferramenta (saída 2, nada escrito).
- `d4cc1681`: `native_shader_captured.cpp`. Com `EDEN_NATIVE_HOST_FACTS=<arquivo>`, `UserHost`/`UserProfile` passam a
  `HostFromFacts`/`ProfileFromFacts`, réplica do construtor do `PipelineCache` (`vk_pipeline_cache.cpp`) e do que ele lê de
  `vulkan_device.h`/`.cpp` (substituições por driver do construtor do `Device`, `GetSuitability`,
  `RemoveUnsuitableExtensions`); a emissão de compute usa `ComputeProfile` (o `compute_profile` de `CreateComputePipeline`);
  o caso de task e mesh aplica as recusas de pipeline do dispositivo (`MeshLimitsFromFacts` com `MeshDraw::CheckPipeline`,
  e a recusa sem a extensão antes da emissão, como `CreateGraphicsPipeline`). Cada campo diz o acessor que espelha; o topo
  diz que é réplica e que quem mudar o construtor muda a réplica. Fato que falta ou `missing` derruba o caso com a chave
  no texto. Sem a variável, o host e o perfil escritos à mão ficam como estavam (agora `HandWrittenHost`/`HandWrittenProfile`),
  calculados uma vez por caso em vez de por programa (mesmo valor). Caso oculto novo `[.host-facts]` (38 asserções): a
  réplica sobre os dois arquivos, contra o que o código dá para esses drivers, e as falhas por chave. `env-switches.md` e
  `code-index.md` no mesmo commit.
- `01ac4f15`: `tools/dumps/pipeline_cache.py` (`list`, `summary`, `extract`) e o teste com cache sintético.

**Procurado e reaproveitado.** `code-index.md`, `tools/README.md`, `native-ir-diff`, `ir_suite.sh`: não havia leitor de
perfil do Vulkan nem do `vulkan.bin`. Reaproveitados: `ir_suite.sh` e os objetos do backend do `native-mesh-harness`; o
caso oculto e seus carregadores (`LoadDumpedCode`, `ReadDumpEnv`, `DumpedGraphicsEnvironment`) sem mudança; o
`MeshDraw::CheckPipeline` real (`video_core/mesh_draw.h`, puro) em vez de uma cópia; o estilo e o padrão de teste de
`shader_zip.py`; o formato `.env` de `ShaderDumpEnv::Format`, replicado em Python (sem C++ no leitor, como pedido).

**Os três braços no zip inteiro (medido; extração nova, 6.629 arquivos; `EDEN_NATIVE_SPIRV_CHECK`, `EDEN_NATIVE_INFO_REPORT`
e `EDEN_NATIVE_SPIRV_OUT`; um processo por braço).**

| Braço | Compute: programas / falhas / emitidos | Task e mesh | Fragmento e vértice | Módulos emitidos | spirv-val |
| --- | --- | --- | --- | --- | --- |
| base `b0d607ab` | 203 / 14 / 189 | 24 emitidos | 789 fs, 684 vs emitidos | 1.686 | — |
| sem a variável | 203 / 14 / 189 | 24 emitidos | 789 fs, 684 vs | 1.686 | 1 inválido |
| fatos da RTX 5060 Ti | 203 / 14 / 189 | 24 emitidos | 789 fs, 684 vs | 1.686 | 1 inválido |
| fatos da RX 9070 XT | 203 / 14 / 189 | **24 recusados** ("task/mesh program on an AMD driver") | 789 fs, 684 vs | 1.662 | 1 inválido |

As 14 falhas de compute são as mesmas nos quatro braços, linha a linha (13 "constant read the emulator did not make", 1
"Failed to track indirect branch"); o inválido é o mesmo `04007ef01f8ae000_2cc7874b7b861059_fs` (`PrimitiveId` sem
`Geometry`). **Sem a variável = base, byte a byte:** os 1.686 módulos e as linhas do `EDEN_NATIVE_INFO_REPORT` iguais aos
de `b0d607ab`; os totais batem com S16.30 (1.686 traduzidos e emitidos, as mesmas 14 falhas, o mesmo módulo inválido;
por título e estágio, a tabela de lá). Com o binário final, os três braços foram rodados de novo e deram módulos idênticos
aos da primeira rodada.

**A.5: onde a RTX 5060 Ti real difere do host e do perfil escritos à mão (medido pelos campos; todos os outros campos de
`Profile` e `HostTranslateInfo` são iguais, inclusive os limites de descritores).** A coluna "módulos" conta, sobre os
1.686, os que mudam quando só esse campo volta ao valor escrito à mão (uma rodada por campo):

| Campo | À mão | Real | Quem está certo | Módulos |
| --- | --- | --- | --- | --- |
| `profile.support_fp32_denorm_preserve`, `support_fp32_denorm_flush` | sim, sim | não, não | o real: `vk_pipeline_cache.cpp:484` e seguinte leem `shaderDenormPreserveFloat32`/`FlushToZeroFloat32`, falsos no driver 610.88 | 761 (quase toda a emissão: modos de execução) |
| `host.support_float16` (tradução) | sim | não | o real: `vulkan_device.cpp:588`, o construtor desliga `shaderFloat16` na NVIDIA Ampere ou mais nova; a arquitetura vem de `primitiveFragmentShadingRateWithMultipleViewports` (verdadeiro) | 320 (269 fs e 37 cs do Ocarina, 11 cs e 1 fs do FE, 2 cs de `040077201be50000`); muda o IR: 22 linhas de contagem de instruções |
| `compute_profile.prefer_subgroup_ballot_reduction` | não | sim | o real: `vk_pipeline_cache.cpp:1534`, programa com cópias nativas, NVIDIA e operações aritméticas de subgrupo; o caso usava o perfil do construtor para compute | 46 compute |
| `profile.support_shader_quad_control` | não | sim | o real: `vk_pipeline_cache.cpp:498`, `IsKhrShaderQuadControlSupported` (extensão e recurso presentes) | 26 fs |
| `profile.required_guest_warp_size_stages` | 0 | bit de compute | o real: `vk_pipeline_cache.cpp:551` (AMD.1, entrou depois do perfil escrito à mão) | 0 (na NVIDIA `GuaranteesGuestWarpSize` já vale pelo máximo de 32) |

União: 1.074 dos 1.686 módulos mudam entre "sem a variável" e "fatos da RTX 5060 Ti"; nenhuma tradução passa a falhar ou
deixa de falhar. **Não corrigi os valores escritos à mão** (fora do pedido); a lista é para o planejador decidir se o padrão
do caso passa a ser o arquivo da RTX 5060 Ti.

**O braço da AMD contra o da NVIDIA (medido).** Campos que diferem do escrito à mão, além dos da tabela: subgrupo máximo 64,
`warp_size_potentially_larger_than_guest`, sem `has_broken_fp16_float_controls`, `need_gather_subpixel_offset`, controles de
float só de 32 bits (`support_separate_*` falsos), denormal fp16 descartável, sem `VK_NV_viewport_array2` e sem passthrough
de geometria, alinhamento de storage 4, limites de descritores 2^32−1 e 8 dinâmicos, `needs_demote_reorder`, sem a redução
por cédula. Módulos que mudam da NVIDIA para a AMD: 1.318 dos 1.662 emitidos nos dois; 29 linhas de contagem de instruções.
- **Task e mesh:** os 24 recusados antes da emissão, como o emulador recusa: `RemoveUnsuitableExtensions`
  (`vulkan_device.cpp:1492`) desliga `VK_EXT_mesh_shader` em driver AMD, e `CreateGraphicsPipeline`
  (`vk_pipeline_cache.cpp:1079`) recusa o pipeline com o motivo `AmdDriver`. A réplica reproduz as duas coisas
  (`MeshLimitsFromFacts`, e o caso lança o `Name` da recusa no passo "pipeline"); na NVIDIA o `CheckPipeline` com os
  números da emissão não recusa nenhum dos 24.
- **HMMA do FE: diferente do esperado no pedido.** Com os fatos reais da RX 9070 XT, **nenhum** compute do FE é recusado: o
  AMD.1 (`0a699153`, `hmma-design.md` "Pedido AMD.1") está nesta árvore, e o dispositivo aceita exigir 32 lanes em compute
  (`requiredSubgroupSizeStages` 0xf0 inclui compute), então `GuaranteesGuestWarpSize(Compute)` vale. **A recusa do log do
  usuário se reproduz** trocando só esse fato por 0xd0 (sem compute) numa cópia do arquivo: exatamente **10** computes do FE
  caem em "Software HMMA requires a guaranteed 32-lane subgroup with shuffle support" (`emit_spirv_tensor.cpp:34`), o número
  de pipelines recusados da nota de 2026-11-13 em `hmma-design.md`. O caso `[.host-facts]` guarda as duas leituras.

**Parte B, o cache de pipelines (verificado e medido).** O leiaute da versão 39 é o de hoje: entre `8a93fa65` (o build do
usuário, `CACHE_VERSION = 39`, de `0d52200a` a `03324236`) e a ponta, `shader_environment.cpp` só muda no lowering
(`LowerNativeCode`), e `shader_environment.h`, `environment.h`, `stage.h`, `program_header.h`, `fixed_pipeline_state.h`,
`vk_graphics_pipeline.h`, `vk_pipeline_cache.h`, `program_address_map.h` não mudam; as subidas 40 a 43
(`03324236`, `3f6249e1`, `731dd1ec`, `ce0fdb49`) foram pela saída do lowering. Chave de compute: 24 bytes; gráfica: 1.056
(`sizeof(FixedPipelineState)` = 1.008, compilado na nuvem). Os dois arquivos são lidos até o último byte, sem problema:

| Cache | Pipelines | Programas distintos | No zip (mesmo título) | Fora do zip | Combinações |
| --- | --- | --- | --- | --- | --- |
| Ocarina `0400486024dec000` | 1.312: 1.220 gráficos, 92 compute | 946: cs 92, fs 447, ms 21, ts 2, vs 384 | 946 | **0** | vs+fs 1.075, ts+ms+fs 145, cs 92 |
| FE `04007ef01f8ae000` | 1.504: 1.454 gráficos, 50 compute | 662: cs 50, fs 326, vs 286 | 662 | **0** | vs+fs 1.454, cs 50 |

Nenhum programa dos dois caches tem bloco nativo (contagem de instruções nativas zero em todos). Um programa entra uma vez
por pipeline: 344 do Ocarina e 292 do FE estão em mais de um, e 183 e 174 deles leram palavras de constant buffer
diferentes em pipelines diferentes (até 47 e 91 variantes do `.env`); o código é sempre o mesmo para o mesmo hash.

**`extract` funciona e foi conferido contra o zip:** os 1.608 `.ash` extraídos são iguais byte a byte aos do zip (946 e
662), e o `.env` de cada programa do zip é igual a uma das variantes do cache (no nome simples, a última variante do
arquivo: 922 de 946 e 661 de 662; as outras 25 batem com outra variante). **O caso oculto sobre os programas extraídos**
(sem a variável, nome simples): 1.608 traduzidos e emitidos, nenhuma recusa (cs 92+50, fs 447+326, ms 21, ts 2,
vs 384+286), spirv-val com o mesmo único inválido do FE. Com todas as variantes do Ocarina (`--variants`, 1.424 arquivos):
1.424 traduzidos e emitidos. Como os caches não trazem programa que o zip não tenha, o ganho deles é a **chave** (que
programas andam juntos e o estado fixo) e as variantes do ambiente, não programas novos.

**Decisões locais.**
1. Ferramenta em `tools/host-profile/` com subcomandos `facts`, `update`, `check` (o pedido falava em `--check`).
2. Chave dos fatos = nome da estrutura do perfil; a única troca de nome aceita é a de robustness2 (EXT → KHR, mesmo
   leiaute), dita na ferramenta.
3. A réplica cobre só dispositivos Vulkan 1.3 ou mais novos e, na NVIDIA, só o primeiro ramo de `GetNvidiaArchitecture`
   (`VK_KHR_fragment_shading_rate`); Qualcomm recusa (o teste de versão do driver não está replicado). Cada caso recusa
   em voz alta.
4. `compute_profile` e as recusas de mesh entram na réplica (estão no caminho que o emulador percorre para esses
   programas), só com a variável.
5. O caso `[.host-facts]` é oculto: lê os arquivos de `docs/reference` por `__FILE__`.
6. No cache, programa repetido com outras palavras de constant buffer é variante, não problema; `extract` escreve a última
   do arquivo no nome simples (o `DumpImpl` sobrescreve o dump a cada pipeline montado) e `--variants` escreve as outras
   como `<título>-cachev<versão>-v<n>_…`. O mesmo hash com outro código ou outro campo fixo é problema.
7. Casamento com o manifesto do zip pelo título do nome do arquivo do cache, hash e estágio.

**Mutações (temporárias, desfeitas).** host_profile (8): `missing` adivinhado como `false`; flag desconhecida pulada;
sem o apelido de robustness2; sem ordenar; `check` cego a arquivo velho; booleano sem conferência de tipo; extensão
ausente como `missing`; sem conferir o `$schema`: todas derrubadas por asserção. pipeline_cache (12): deslocamento de
compute sempre 0x50; zero com base (`0x0`); cbuf sem ordenar; sem o preenchimento do `DumpImpl`; bytes sobrando
ignorados; contagem de ambientes sem conferência; conflito de código ignorado; primeira variante no nome simples;
manifesto sem título; versão sem conferência; hash pedido e ausente calado: derrubadas por asserção; estágio sem
conferência: o teste cai pela exceção (`KeyError`) da própria ferramenta, não por asserção. Réplica (11, pelo caso
`[.host-facts]`): sem o desligamento de fp16 da NVIDIA; sem o da AMD; `warp_size_potentially_larger_than_guest` falso;
mesh ligado em driver AMD; `missing` aceito; independência de float sem conferir o valor; `needs_demote_reorder` falso;
redução por cédula em qualquer fabricante; preservação de denormal fp32 sempre ligada; estágio exigível lido do bit de
fragmento; só o controle de tamanho, sem o estágio. A primeira forma da penúltima (bit de fragmento) sobreviveu às
asserções sobre os dois arquivos reais, que têm fragmento e compute: entrou a asserção sobre a cópia com 0xd0, que a derruba.

**O que não rodou e por quê.** O `[.host-facts]` e o caso oculto não rodam no `tests.exe` por padrão (ocultos). Não rodei
os braços com `EDEN_NATIVE_IR_DUMP` (a contagem de módulos e as linhas de informação bastaram para atribuir as mudanças).
A réplica não foi comparada com um log do emulador na RX 9070 XT linha a linha (o log `daa290cd` é anterior ao AMD.1); a
comparação possível foi a da recusa de HMMA acima. Nada do zip mudou (`shaders.zip` intocado).

### S16.34 Rodada do marco no Windows: `dev` `1b3b73bd` compila e roda o Ocarina; sombra escura que pisca; o que o log diz do que foi feito e do que vem (planejador, 2026-11-14; partida `212152`, `base`, em `docs/logs/2026-11-13-dev-1b3b73b/`)

**Relato do usuário:** "tá quase boa, apesar da velocidade ruim"; "às vezes agora pisca uma sombra escura em alguns mesh,
mas não é tão comum como eram as luzes. Depende de como mexe a câmera; ela parada não pisca." Sem captura.

**O que a rodada valida (medido no log, uma partida).**
- **Primeira compilação MSVC (19.51) de tudo o que entrou depois de `daa290cd`**: a reestruturação do lowering, a
  corrida G, M16, a etapa 1 do HMMA na AMD, o cache 43. Compila e roda.
- Nenhuma recusa de shader (`Work outcomes`: rejeitados por exceção 0/s em draws e dispatches), nenhum aviso de bit fora
  da forma (`native_form_bits=warn`), nenhum `Lane operation in a compute program without subgroup operations`,
  nenhum `Storage buffer limit`. `[Mesh] pipelines: task 1, mesh 1, refused 0`.
- **M17 fase 1 age e liga sem nulo:** `table entries (7.9.42)` 6,3 a 6,8 mil/s; `table holder null`, `table entry
  unmapped` e `table entry null` em zero; **nenhuma entrada em memória escrita pela GPU** (a limitação declarada de
  7.9.42 não ocorre nesta cena). Os programas com acesso global não rastreado caem de 64 (partida `165754`) para **4**:
  `e28a0a96482ffe9c`, `c98a0371caf8c2c2`, `46ead977825609d9`, `a4a5ce9a34962bfd`, exatamente os da fase 2 que a sessão
  usa (7.9.45).
- **M16 age:** `b8f58972561fa477` saiu da lista de `Storage buffer failed to track`.
- **Custo, contra a partida `165754` do mesmo dia (outra base de código, sem M15 nem M17; não é A/B controlado):** 28,3 FPS
  com 1.402 draws por quadro e 18,7 µs da trás por draw, contra 27,5 FPS, 1.448 e 19,5 µs. Spans (% do tempo de
  parede): `handles` 4,4 → 7,9, `resolve` 3,9 → 5,0, `storage bind` 2,9 → 3,8. Não foi demonstrada regressão; o braço
  `native_table_pointers=off` continua devido.

**A sombra que pisca: três candidatos com mecanismo, nenhum demonstrado.** O que muda com a câmera é a **resolução
dinâmica**: o alvo principal é recriado até 57 vezes em 4 s, com 57 tamanhos (lados de 1.811 a 1.920), e fica em 0 a 2
recriações com a câmera parada (linha D1, por janela).
1. **As janelas de 7.9.22 nos dados que a fase 1 e M16 passaram a ligar.** Fora dos 8 MiB a partir do ponteiro, o que
   a GPU escreve fica só no buffer do host e **é apagado quando a página sobe de novo**, e o dado da CPU chega com
   atraso de até um quadro. No log: 447 bindings de compute escritos por segundo **sem alcance provado** (só a janela é
   marcada); 25,5 mil usos por segundo em que a parte além da janela não foi sincronizada; o tamanho por binding
   ligado subiu de 12,6 para 30 a 43 MiB. A referência precisou de três rodadas de tamanho para as mesmas tabelas
   (8 MiB, 64 MiB, 1 GiB). **Teste sem recompilar: perfil `win0`** (as duas janelas em zero, o exato de 7.9.2; mais lento).
2. **`contained_images=discard`** (7.10.18) e o envio pulado de P-2a, que agem justamente quando o alvo é recriado.
   **Teste sem recompilar: perfil `keep`** (`EDEN_POLICY=contained_images=keep`). P-2a não tem chave.
3. **A tabela de sombras das luzes locais (`CB0+0x520`).** `aspect is not depth` vai de 0 a 6.655/s por janela, sem
   acompanhar as recriações (277 a 289 s: 0 a 2 recriações e ~5 mil/s): o índice lido resolve para imagem que não é de
   profundidade de forma estável, e aí ligamos a view nula, como a referência faz sempre (S16.32). **O que o log não
   conta é quando ele resolve para uma imagem de profundidade que não é o mapa de sombra**; isso daria sombra errada
   sem aviso. S16.32 fechou este fio cedo demais: "os dois lados recebem view nula" só vale para os casos avisados.
   Sem chave para testar; pede build.
- Também sem chave: C-2 (o laço de instâncias na frente; `not sent by the front` 183 mil/s).
- **Roteiro (windows-pending, primeira linha):** `win0`, `keep` e `tpoff`, uma partida curta de cada, mexendo a câmera do
  mesmo jeito no lugar onde pisca. Se nenhuma tirar o defeito, o próximo build leva chaves para P-2a, C-2 e a regra
  da view nula da referência.

**Impacto no que vem.**
- **Fase 2 de M17 (7.9.46): a suposição "poucos dispatches por quadro" é falsa no geral.** São 2,1 a 3,3 mil dispatches
  nativos por segundo (80 a 110 por quadro), e o compute é 4,4% do tempo de parede da trás. Quantos são dos cinco
  programas, o log não diz. Antes da etapa B: contagem de dispatches por programa (estatística barata), e o memo de
  ligação de compute deixa de ser "para depois". A etapa A (tradutor) não muda.
- **Chaves que faltam:** P-2a e C-2 mudaram padrão sem modo selecionável (`AGENTS.md` 4.1). Entram como política no
  próximo build com código, junto com a regra da view nula da tabela de sombras, para a bissecção sair sem recompilar.
- **Velocidade (o usuário: "a velocidade anterior já era péssima").** A frente espera a trás 72% de cada segundo em
  drenos (`macro memory` 21 mil/s, 41%; `semaphore acquire` 26%; `native acquire` 5%); a trás está ocupada 74 a 84%
  (`prepare draw` 37,7%, não atribuído 20%, **`clear` 11,3%**, composite 6,7%, compute 4,4%, upload em linha 3,9%). A
  recriação do alvo a cada tamanho custa 20 a 33 ms/s só em criação de imagem. Cauda, **com o cache de shaders sendo
  refeito** (não vale como medida da meta): quadros acima de 40 ms, 260 a 500 por minuto; `1% low` 4 a 6 FPS. Nada
  disso é novo em relação ao mapa de `perf-ledger.md`; a rodada R1 está parada por decisão de 2026-11-10 ("primeiro o
  Ocarina rodar razoavelmente").
- **Preexistentes, iguais na partida anterior:** `Userspace PANIC` aos 98 s (uma vez, o jogo segue); 1.032
  `Unmapped Device ReadBlock` (281 na partida `165754`, mais curta).

### S16.35 A sombra que pisca: as três partidas sem recompilar não tiram o defeito; sem as tabelas de M17 volta o "tudo claro" (planejador, 2026-11-14; relato do usuário e duas capturas, build `e80b389d`, sem log)

**Relato:** "nenhuma variável resolveu. `tpoff` voltou a ficar tudo claro. É sutil nas prints mas durante o jogo é bem
visível as piscadas." Capturas em `docs/logs/2026-11-14-dev-e80b389d/` (`anexo-sombra-pisca-escuro…` e `…-claro…`, o mesmo
ponto de vista com segundos de diferença, 7 FPS com shaders compilando).

**O que as capturas mostram (lido pelo planejador):** a diferença é da cena inteira, não de um objeto: no quadro escuro o
deque, o personagem e o tronco à esquerda estão em sombra fechada e o fundo tem menos névoa; no claro o deque recebe luz
salpicada e o fundo fica mais leitoso. Parece a **luz direta do sol (ou a sombra dela) ligando e desligando**, não um
mapa de sombra de luz local.

**O que os testes eliminam (relato, uma partida cada, sem log):**
- `win0`: as janelas de 7.9.22 **não** são a causa (candidato 1 de S16.34, retirado).
- `keep`: `contained_images=discard` **não** é a causa (metade do candidato 2).
- `tpoff`: sem as tabelas de ponteiros a imagem volta ao estado antigo, "tudo claro". Isto é: **a fase 1 de M17 é o que
  tirou a claridade estourada de fora** (S15.76 e o pedido do usuário de 2026-11-13; validação por relato), e a piscada
  só existe com ela ligada.

**Leitura (hipótese, a mais forte que resta):** a luz passou a depender de dados que a fase 1 liga, e os computes que
ainda leem zero são os cinco da fase 2 (7.9.45), que na sessão do usuário aparecem como os únicos quatro programas com
acesso não rastreado (S16.34). Eles **escrevem por atômicos** (soma e máximo) através dos arrays de ponteiros que não
ligamos, e o resultado deles depende da câmera; o histórico da referência diz que sem essa ligação o passe "escondia
árvores, folhas, névoa e luz do sol" (`8262db06fc`). Câmera parada, resultado estável; câmera em movimento, o resultado
errado muda de quadro para quadro. **Não demonstrado:** continuam possíveis a tabela de sombras das luzes locais
(candidato 3 de S16.34), P-2a e C-2, que não têm chave.

**Decisão:** a rodada da fase 1 está feita (S16.34 e este relato), então a etapa B da fase 2 deixa de esperar. O próximo
build leva a fase 2 inteira (o teste da hipótese) **e** as três chaves que faltam (P-2a, C-2, view nula na tabela de
sombras), para que, se a piscada continuar, a bissecção saia sem recompilar.

### S16.36 Chegada de 2026-11-14: logs dos braços e dos outros jogos no código unificado, e o dump com os nativos aceitos (planejador; zip `vibeden-logs-20261113-221438` e pasta de dump; partidas em `docs/logs/2026-11-13-dev-6423987/` e `2026-11-13-dev-daa290cd/`)

**Fire Emblem no código unificado, aviso cedo (não é a conferência do `main`).** Partida `203814`, `1afafbb` (o mesmo
código de emulador de `1b3b73bd`), `base`, cópia de medida. 20,4 FPS na janela 83 a 103 s (3.570 draws por quadro, 49,1 ms
de quadro, trás ocupada 41,3 ms por quadro, 11,6 µs por draw; a ferramenta marca a janela como **não estacionária**) e 19,6
FPS em 163 a 179 s (3.706 draws). Âncora `c95aa82`, outro dia: 20,2 FPS, 49,5 ms, 3.765 a 3.776 draws, trás 41,0 ms.
**Não foi demonstrada regressão** no tempo de quadro; os draws por quadro não batem com os da âncora (5% a menos na
primeira janela; o padrão `native_gpu_time=nanoseconds` mudou o trabalho da cena, `windows-pending.md`, linha P-1) e não
houve par no mesmo dia nem relato de imagem. Nenhuma recusa de shader, nenhum programa com acesso global não rastreado,
nenhum `Software HMMA`. 4.395 dispatches por segundo (~215 por quadro).

**Os braços da sombra que pisca, agora com log (confirma S16.35).** `win0`: a linha `[NativeStorage] windows` diz 0 MiB
nas duas janelas; `keep`: `contained_images=keep`; `tpoff`: `native_table_pointers=off`, e os programas com acesso global
não rastreado sobem de 4 para **11** (voltam nove dos da fase 1). As três chaves agiram; nenhuma tirou a piscada (relato).
- Custo do exato no Ocarina, uma partida de cada: `win0` 27,3 FPS com 1.591 draws por quadro e 17,9 µs por draw (janela
  141 a 165 s); `base` em `daa290cd` 27,3 FPS com 1.686 draws e 17,1 µs (143 a 243 s, estacionária). **Não aparece no
  Ocarina o custo que as janelas evitam no FE** (lá o exato custou 35% do FPS, 7.9.30). Dado para quando 7.9.22 for
  revisto; nada muda agora.

**Outros jogos no código unificado (`6423987`).** Bananza `221015`: abre e roda (20,5 FPS na janela, shaders compilando,
não estacionária), nenhuma recusa, **7 programas com acesso global não rastreado** (`cb9c6440ee5a7601`,
`94c3a2f4564bcea3`, `ecc39b40125130b4`, `5d282e5b61c7e69c`, `a89dd8c91ac9c01d`, `8e354255c1c3c438` com 18 acessos cada e
`79936d09521a33aa` com 5): M17 não é só do Ocarina, e sem dump do Bananza não dá para dizer se a fase 2 os cobre.
Pokopia `221433`: 53,3 FPS, sem aviso de shader. Mario Tennis Fever `221142`: para no `Configure` do vídeo (G1, conhecido).
Kirby Air Riders `221048`: 19 s de log, sem relatório (não guardada).

**O dump (`2026-11-14-ocarina-6423987`, `docs/dumps/README.md`).** 2.587 arquivos novos: **1.448 nativos aceitos do
Ocarina** (o corpus que faltava para o lowering: até aqui só os recusados e os do FE), 58 programas novos com ambiente
(4 de mesh, 3 computes) e 154 `brx`. O FE não trouxe nada novo. O zip foi a 32,4 MiB (limite subiu para ~40).
- **O que fazer com ele (fila, um subagente, depois do codador da fase 2):** o verificador de vazamento, a paridade de
  proteção e o hash de prova do lowering sobre os 1.448 aceitos (a classe da porta, S16.28, conferida num corpus dez
  vezes maior); o caso oculto sobre os 58 programas novos com os fatos da RTX; e, quando a fase 2 integrar, o critério
  "nenhum outro programa muda" de 7.9.46 de novo sobre o zip inteiro.

### S16.37 Lote de chaves de bissecção: P-2a, C-2 e a tabela de sombras. Desenho curto (planejador, 2026-11-14; classe localizada, cada chave em commit próprio)

**Por quê.** A sombra que pisca (S16.34, S16.35) tem três suspeitos sem modo selecionável: P-2a e C-2 mudaram o padrão
sem deixar como voltar (falta contra `AGENTS.md` 4.1), e a tabela de sombras das luzes locais não tem como ser igualada à
referência. Com as chaves, a próxima bissecção sai sem recompilar.

**As três políticas (L4, `core/policy_registry.h`; lidas uma vez, fronteira de processo, ditas na linha `[Policy]
effective`; `docs/env-switches.md` e `policy-harness` no mesmo commit de cada uma).**
1. `alias_copy_upload=skip|upload`. `skip` (padrão) é o P-2a de hoje (`ocarina-walk-design.md` 39 e 43): o envio da
   imagem nova é pulado quando uma cópia de alias a escreve inteira. `upload` devolve o comportamento anterior a
   `0cd4d43c`: envia sempre. A decisão pura está em `texture_cache/alias_cover.h`; `texture_cache.h` usa CRLF.
2. `front_instance_loop=on|off`. `on` (padrão) é o C-2 de hoje (`ocarina-walk-design.md` 38 e 42): a frente não manda à
   trás as escritas do laço de instâncias. `off` devolve o comportamento anterior a `84c9e69c`: a frente manda tudo. A
   política é lida pela thread da frente na criação; nada de leitura por método.
3. `buffer_table_depth_compare=bind|null`. `bind` (padrão) é o de hoje: o registro de uma tabela de texturas em buffer
   usado num descritor de comparação de profundidade liga a view que o índice resolve (ou a nula, pelos motivos de
   S13.47). `null` liga **sempre a view nula** nesses descritores, que é o que a referência acaba fazendo nos 76
   fragmentos da tabela de `CB0+0x520` (S16.32). A decisão pura está em `texture_cache/buffer_texture_view.h`. Contador
   próprio na linha de S13.47 quando `null` age.

**O que não muda:** com os três padrões, comportamento idêntico ao de hoje (conferir por leitura e, onde houver harness,
por caso). Nenhuma leitura de política em caminho por draw: cada consumidor guarda o valor na criação.

**Testes:** casos da política (padrão, valor selecionável, valor inválido recusado em voz alta, linha efetiva) no
`policy-harness`, com mutações; onde a decisão é cabeçalho puro (`alias_cover.h`, `buffer_texture_view.h`,
`front_instance_loop.h`), um caso por modo no harness que já o cobre (`clear-cover-harness`, o de S13, `cq-harness`),
cada um falhando sob mutação. `msvc-check`. Nenhum desses commits muda a tradução: `CACHE_VERSION` fica.

**No Windows (depois):** uma partida por chave no lugar da piscada, só se ela continuar com a fase 2 de M17.

### S16.38 Relato: as três chaves de bissecção de S16.37 (codador, 2026-11-14; `76e2f1b0..72083ed2`)

```text
Item: S16.37 (chaves de bissecção). Commits: `76e2f1b0..72083ed2` (3 commits, um por chave, branch `refactor-lowering`). Relato: `native-shader-gaps.md` S16.38.
Harnesses: policy-harness: 51, 52 e 53 casos (658 asserções no último), -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, scenarios.py verde, um por commit; clear-cover-harness: 71 casos / 2.393 asserções, seis execuções; cq-harness: as três suítes passam nos seis builds (front_instance_loop 8 casos / 48.055 asserções); ir_suite [buffer-texture-view]: 3 casos / 1.988 asserções.
Mutações: 29 de 29 rodadas derrubadas por asserção: 26 novas ou com o padrão atualizado (15 do registro de políticas, 5 da decisão de P-2a, 2 de C-2, 4 da seleção da view) e 3 antigas da mesma área; controles sem mutação 0.
msvc-check: 0 finding(s) em cada commit (contra o pai); `--all-lines` em `vk_texture_cache_base.cpp`, `vk_graphics_pipeline.cpp` e `vk_compute_pipeline.cpp`: 0 finding(s).
Não compilou na nuvem: `texture_cache.h` e `texture_cache_base.h` (templates), `maxwell_3d.cpp`, `pipeline_helper.h`, `vk_graphics_pipeline.*`, `vk_compute_pipeline.*`, `back_thread_stats.cpp` (sintaxe pelo msvc-check).
Só o Windows confirma: a linha `[Policy] effective` com as três entradas e cada modo agindo no jogo.
Custo esperado: nenhum caminho por draw ou por método novo com os padrões (um `bool` constante por pipeline, por cache de texturas e por estado da frente; um `&&` a mais na decisão de C-2 e na de P-2a).
Lacunas locais decididas: onde cada consumidor guarda o valor; o que "null age" conta (abaixo).
Parei por: fim da entrega.
```

**As três chaves (cada uma idêntica ao comportamento de hoje no padrão; verificado por leitura e por caso).**

| política | padrão (hoje) | modo de bissecção | quem guarda o valor | o que volta |
| --- | --- | --- | --- | --- |
| `alias_copy_upload` (`76e2f1b0`) | `skip` | `upload` | `TextureCache`, membro `const` lido na construção | antes de `0cd4d43c`: a imagem nova do `JoinImages` sempre recebe o envio da memória do jogo. `0cd4d43c` só reordenou o registro dos aliases (comportamento igual); o pulo é de `a7d8fd81`. O clear que cobre a imagem continua pulando nos dois modos |
| `front_instance_loop` (`0eb0903b`) | `on` | `off` | `FrontInstanceLoop::Tracker` (`SetSkipping`), posto por `Maxwell3D::Front` ao criar o estado da frente | antes de `84c9e69c`: `SkipExecutable` nunca devolve `true`, então `FrontWrite` segue o caminho de antes para as três escritas (mandada, `instance_pending` e registradores como antes, a trás limpa as falhas nativas como antes). O rastreador ainda segue o modo de draw, sem decidir nada; `Reset` não muda a chave |
| `buffer_table_depth_compare` (`72083ed2`) | `bind` | `null` | cada pipeline do Vulkan (gráficos e compute), membro `const` lido na criação, passado a `PushImageDescriptors` | descritor de comparação de profundidade de tabela em buffer liga a view nula onde ligaria uma view; contador `depth compare off by policy (S16.37)` |

**Decisões locais.**
- **`buffer_table_depth_compare=null` age só onde muda a ligação:** registro que já seria nulo pelo motivo próprio (S13.47)
  fica com o motivo dele; o contador novo diz quantas ligações a política tirou. Com `buffer_table_depth_on_color=bind`, a
  view de cor que seria ligada também vira nula.
- **Valor guardado:** P-2a no cache de texturas (um por processo), C-2 no estado da frente (recriado a cada início do
  split), a tabela em cada pipeline. A leitura de `buffer_table_depth_on_color` em `PushImageDescriptors`, que já existia
  por chamada, ficou como estava (fora do pedido).
- **Classificação no registro:** `skip` e `on` como `experimental` com a nota "new default; A/B against … owed before
  main" (mudaram o padrão sem A/B, `AGENTS.md` 4); `null` como `experimental` com a nota "bisection: …".

**Testes (cada um derrubado por mutação).** `alias_cover.cpp`: o mesmo alias que cobre a imagem pula no padrão e envia
com `upload`; o clear que cobre continua pulando. `front_instance_loop.cpp`: com o rastreador desligado nenhuma escrita é
deixada de fora e a trás acumula como a frente completa; `Reset` mantém a chave. `native_shader.cpp`: as 320 combinações
contra a regra escrita, nos dois modos. `policy.cpp`, um caso por chave: padrão, valor selecionável, valor inválido
recusado em ERROR com o padrão mantido, linha efetiva e índice no registro.

**Não rodou.** Windows; o resto do `native_shader.cpp` (só a seleção da view mudou); frame-stats-harness (a linha D4 não
mudou de forma).

**O que a rodada no Windows precisa mostrar.** No log, `[Policy] effective: ...` terminando em `, alias_copy_upload=skip
(origin: default; experimental: new default; A/B against upload owed before main; boundary: process),
front_instance_loop=on (origin: default; experimental: new default; A/B against off owed before main; boundary:
process), buffer_table_depth_compare=bind (origin: default; compat; boundary: process)`, e com cada chave a sua entrada com
`(origin: EDEN_POLICY; ...)`. Com `EDEN_BACK_THREAD_STATS=1`: `alias_copy_upload=upload` leva a zero `Upload skipped, a
whole alias copy covers it` na linha D1; `front_instance_loop=off` leva a zero `not sent by the front` na linha D4;
`buffer_table_depth_compare=null` dá `depth compare off by policy (S16.37)` acima de zero na linha `Back thread tables and
ranges` do Ocarina. Uma partida por chave no lugar da piscada (S16.37).

### S16.39 O lowering conferido no corpus novo: 3.146 programas nativos, zero vazamento (planejador, 2026-11-14; rodada de subagente de leitura em `08f0c288`, nada commitado; números verificados por comando no relato dele, não repetidos pelo planejador)

**Corpus:** os 3.202 nativos `.bin` do zip (Ocarina 3.055, dos quais **1.448 aceitos** que nenhuma verificação tinha
visto; Fire Emblem 112; Bananza 33; `040077201be50000` 2), 3.146 distintos.

| verificação | cobertura | resultado | contra S16.22 e S16.28 (corpus antigo) |
| --- | --- | --- | --- |
| verificador de vazamento (`leak_check.sh`, modos `s1g0b1` e `s1g1b1`) | 3.146 programas, 427.914 e 415.209 codificações; só os 1.448: 126.043 e 112.732 | **0 vazamentos**; 0 palavra de saída fora da tabela de decodificação | igual (0) |
| bits fora da forma (`proof.sh`, `native_form_bits` `warn` e `refuse`, 12 modos) | 38.424 linhas por execução | 0 anomalia e 0 nota em todas; nenhuma recusa por forma em `refuse` | igual (0 em 19.200) |
| aceitação hoje dos 1.448 | 1.448 | **1.448 aceitos** no modo do emulador (`s1g0b1`); 2 só entram pelo modo de barreira NoOp, como já era | — |
| aceito em `b0` baixa igual em `b1` (digests do `proof.sh`) | 1.446 aceitos, 1.623 `brx`, 79 antes recusados | todos iguais; nenhum aceito em `b0` é recusado em `b1` | — |
| paridade de proteção (`shadow_parity.sh`) | o zip inteiro | (a), (a2), (b), (c): 0 instruções; **(e-refuse): 4 instruções em 2 programas** | novo: (e) era 0 |

- **O achado (e-refuse):** opcodes `0x213` e `0x827` em `0400486024dec000_native_296c6c7500_accepted_stage0.bin` (e num
  gêmeo de mesmo conteúdo): o nosso lowering protege os registradores da instrução e a tabela da referência a recusaria.
  Não é vazamento (é o contrário: aceitamos com proteção o que ela recusa). Fica anotado para a paridade por commit de
  correção (`architecture-plan.md` 12.5 A); nenhuma ação agora.
- **Âncoras para a próxima mudança do lowering** (não havia base para este corpus): sha256 dos digests do `proof.sh`
  sobre o zip inteiro, `54486fef…214a3` (`refuse`) e `c5a92181…2546c` (`warn`); os arquivos ficaram no rascunho da
  sessão e não foram guardados: quem mexer no lowering gera a base na própria árvore antes de mudar.
- **Lacuna de ferramenta:** o `cfg_cmp` de `modes.sh` ignora os `_accepted_` (o filtro só deixa passar `brx` e
  `rejected_at`); com o filtro ampliado num adaptador de rascunho, os 1.448 dão 429 iguais, 1.017 sem barreira, 2 só
  pelo NoOp, nenhum `diff`. Ampliar o filtro é mecânico e entra no próximo lote de ferramentas.
- O zip tem 33 nativos do Bananza (chegadas antigas): entraram nas verificações acima sem achado.

### S16.40 Correções e achados que a ferramenta de saúde trouxe ao reler as partidas guardadas (planejador, 2026-11-14; `tools/perf-report`, relato no `README.md` dela, "History")

- **Correção a S16.36 ("de 4 para 11" programas com `native_table_pointers=off`): o número certo é 64.** Eu contei
  linhas; o aviso `NoteUntrackedGlobalAccesses` é raleado (as oito primeiras ocorrências e depois potências de dois), e o
  contador que a própria linha traz ("programs in this game") chega a 64 na partida `215651`. Com `bind` são 4 nos dois
  modos de contar. É o mesmo 64 da partida `165754` (S16.34). O texto de S16.36 fica como está; vale esta linha.
- **Fire Emblem `203814`, sinais que a leitura à mão não pegou (medidos pela ferramenta, uma partida):** 30.095
  bindings nativos de storage ligados como nulos por `unmapped` até o fim da partida; `image view index … is past the
  pool` 4.194.304 ocorrências e `sampler index … is past the pool` 1.048.576 (27 e 25 linhas raleadas); `null table
  elements … excluded by tag` até 23.224/s. **Não dá para datar pelos logs guardados:** relidas com a ferramenta, a
  partida da âncora (`091337`, `c95aa82`) e a de `2258780` (`215807`) não têm esses contadores ("not in this log"; eles
  entraram depois, com a auditoria de S16.16), então o que mudou foi a visibilidade, não necessariamente o
  comportamento. **Não se sabe se têm efeito na imagem**; os índices além do pool já eram achado lateral aberto
  (S16.24). No mais, a âncora relida dá 20,5 FPS com 3.703 draws por quadro e cauda de 1.119 quadros acima de 40 ms por
  minuto; a `203814` dá 20,4 FPS, 3.570 draws e 897 por minuto: **não aparece regressão do FE** (dias diferentes).
- **Cauda automática do Ocarina `212152`:** 116 a 350 s, 460 quadros acima de 40 ms por minuto, `1% low` 1,4 FPS, com a
  compilação de shaders dentro. No trecho escolhido à mão (173 a 222 s) a ferramenta dá 262 por minuto e 6,6 FPS, contra
  261 e 6,3 da conta manual de S16.34.


### S16.41 M-3 conferido contra a referência nos programas do zip: não é diferença, e não explica a sombra que pisca (planejador, 2026-11-14; código lido em `66af9008` e no Lichii `87d84d5`; varredura do `docs/dumps/shaders.zip`)

**Por que foi conferido.** A medida do canal de degradação (R4, `architecture-plan.md` 12.6.4, na branch) mostrou a entrada de M-3
(`BAR.SYNC` emitido como `OpControlBarrier` só com `WorkgroupMemory`) em 48 computes do zip, 27 do Ocarina. S16.16 dizia que o
fork difere aí, e a hipótese da sombra de S16.35 aponta para computes de culling. Era candidato barato de conferir.

**O que a referência faz (verificado).** Só marca memória coerente em dois casos, e os dois partem de uma forma da instrução:
1. `LDG` nativo `0x981` com a palavra 2 igual a `0x0c1ebd00` (endereço por descritor, 128 bits, ordenação 5): o lowering dela põe
   o bit 46 no `LDG` do Maxwell (`frontend/ampere/lower_to_maxwell.h`, `scoped_descriptor`), o frontend lê `LoadCache::CG` só em
   programa nativo (`load_store_memory.cpp`), o `Info` ganha `requires_coherent_global_memory`, o membro do SSBO é decorado
   `Coherent` e a barreira soma `UniformMemory`. Para o bit 77 nas outras formas, o comentário dela: "needs nothing extra".
2. `SUST` com `.BA` (endereço em bytes) em compute nativo: `image_coherent`, imagem `Coherent`, barreira com `ImageMemory`.

**O que o nosso faz com essas duas formas (verificado).** Recusa as duas, não degrada: a palavra 2 `0x0c1ebd00` cai em
`native global load uniform addressing mode` (`lowering/memory.h`, `LowerGlobalLoad`: não casa com a forma de descritor
`0x0c1e1100` nem com a uniforme `0x081e8100`), e `.BA` lança `NotImplementedException("BA")` em `surface_load_store.cpp`. Para o
bit 77 a 80 igual a 5 nas formas que aceitamos, o nosso lowering é mais forte que o dela: um `MEMBAR` de escopo de dispositivo
antes e depois da leitura.

**Ocorrência no zip (medido, uma varredura).** 3.202 binários nativos (`*_native_*.bin`): 33.093 palavras na forma uniforme do
`LDG`; **nenhuma** na forma de descritor, forte ou não. Logo nenhum programa do Ocarina, do Fire Emblem nem dos outros títulos do
zip pediria memória coerente na referência, e ela emite para eles a mesma barreira que nós. Como ela mostra a cena certa com
essa emissão, **M-3 não é candidato à sombra que pisca** (grau: verificado no código das duas e medido no zip; o Bananza não
tem dump e fica fora da afirmação).

**Consequências.**
- A linha de M-3 em S16.16 ("difere") vale só para as duas formas acima, que aqui são recusa. Portar a marcação coerente passa a
  ser parte de **aceitar** essas formas, quando um jogo as trouxer (a recusa aparece no log com o motivo); não é item hoje.
- A entrada `barrier_without_device_memory` do R4 desce de `image` para `informational`, com este motivo na descrição: com
  gravidade de imagem ela marcaria toda partida do Ocarina e do Fire Emblem para sempre, escondendo sinal de verdade. Entra com
  o próximo bloco que tocar `degradation.h`.
- Fica de pé, como possibilidade nossa e não da referência: no console a memória é sempre coerente, e no host um SSBO sem
  `Coherent` pode ter leitura reaproveitada pelo compilador do driver através da barreira. Se um compute com barreira aparecer
  num defeito, o teste é decorar `Coherent` e somar `UniformMemory` nos programas com barreira que escrevem memória de
  dispositivo (os 48), atrás de política, com medida de custo. **O que derrubaria a conclusão de hoje:** um dump com a forma
  `0x0c1ebd00` ou com `.BA`, ou a referência passando a marcar por outro critério.

### S16.42 Fire Emblem: os índices além do pool são palavras de ponto flutuante lidas como handle; não são evidência para `TextureHeaderIndex` (planejador, 2026-11-14; partida `203814`, relida linha a linha)

**Por que foi olhado.** S15.75 deixou o critério: se um índice de view além do pool couber como deslocamento de cabeçalho
(`índice × 32`, a regra `TextureHeaderIndex` do Lichii e do Fritchii), o porte entra com essa evidência. A partida `203814` do
Fire Emblem tem 4.194.304 ocorrências de view e 1.048.576 de sampler além do pool (S16.40), e seis das linhas raleadas dizem
`0x80000 … would be index 0x4000, inside the pool`. Parecia a evidência.

**O que as linhas mostram (medido, as 27 linhas de view e as 25 de sampler da partida).**
- **Views:** 20 valores distintos em 27 linhas, espalhados por todo o intervalo de 20 bits (`0x1bc10`, `0x3126f`, `0x7a661`,
  `0xc50aa`, `0xe88c6`, …). Seis são múltiplos de 32 e caem dentro do pool (`0x80000`, `0x7f000`, `0x72d80`, `0x256c0`,
  `0xaad80`, `0xd4b80`); catorze não são múltiplos de 32.
- **Samplers** (limite `0x1ff`), entre eles: `0x340`, `0x3a0`, `0x3f0`, `0x434`, `0x44e`, `0x469`, `0xba3`, `0xba8`,
  `0xbe5`, `0xbf0`, `0xc08`, `0xc12`, `0xc13`, `0xc17`, `0xc20`. O índice de sampler são os 12 bits altos da palavra. Como
  12 bits altos de um `float` de 32 bits, esses valores são números comuns: `0x3f0` é 0,5 a 0,56; `0xbf0`, −0,5; `0x434`,
  ~200; `0x44e` e `0x469`, milhares; `0xc08` a `0xc20`, −4 a −36; `0x340` e `0x3a0`, coeficientes pequenos.
- Os outros três jogos da rodada (Bananza `221015`, Pokopia `221433`, Mario Tennis `221142`) e o Ocarina `212152` não têm
  nenhuma linha dessas.

**Leitura (hipótese forte, pelo padrão dos valores; a origem não foi rastreada).** As palavras lidas como handle são dado de
ponto flutuante do jogo, não handles em outra forma: algum descritor de textura do Fire Emblem lê palavras de um cbuf além
de onde os handles estão. Candidato natural, não verificado: um array de texturas de índice dinâmico cujo tamanho o tradutor
estima para cima (`dynamic_texture_index_clamped` em 79 fragmentos do jogo na medida do R4), de modo que cada montagem de
descritor lê também os vizinhos do array. Isso casa com o volume por draw e com a imagem do jogo não mostrar defeito: o shader
só indexa os elementos de verdade. Os seis múltiplos de 32 são acaso.

**Decisões.**
- **Nada se porta com esta evidência.** `TextureHeaderIndex` continua sem ocorrência medida em jogo nosso; o critério de
  S15.75 fica como está, e passa a exigir que o valor seja handle plausível (os 12 bits altos dentro do pool de samplers,
  ou zero), não só que caiba.
- **Para o bloco `[Health]` do R5** (`architecture-plan.md` 12.6.8, na branch): no Fire Emblem `view_index_past_pool` e
  `sampler_index_past_pool` vão marcar toda partida. Enquanto a origem não for separada, esses dois sinais ficam dizendo
  o total, mas a leitura da rodada do FE não os trata como regressão (anotado em `windows-pending.md`, linha do FE).
- **Item aberto, de custo e de ruído, não de imagem (ordem 5 de `AGENTS.md` 1):** achar qual descritor lê as palavras a mais
  (um `EDEN_NATIVE_INFO_REPORT` com o tamanho de cada array dinâmico por programa do FE, ou o aviso dizendo o hash do
  programa e o elemento) e cortar o array no tamanho que o programa prova. **O que derrubaria a leitura:** a origem ser um
  handle direto (não elemento de array), ou um jogo em que o valor além do pool seja handle plausível.

### S16.43 A sombra que pisca: busca no histórico da referência, e o primeiro candidato conferido no código (planejador, 2026-11-14; levantamento de leitura por subagente sobre `docs/reference/fritchii-v5.8.4-4f5c531/patches-since-2026-10-01.txt.xz`, 1.368 commits de 2026-10-02 a 2026-11-11; conferido pelo planejador só o que está dito como verificado)

**Método (`AGENTS.md` 8, passo 0).** As mensagens e os comentários acrescentados dos 1.368 commits foram varridos por 40
palavras do sintoma (flicker, shadow, sun, culling, stale, fence, barrier, indirect, …); 458 mensagens casaram, ~90 foram
lidas inteiras e ~60 commits entraram na tabela do relato, cada um com veredito por `grep` de um identificador do patch em
`src`. Scripts e contagens em `scratchpad/refsearch` da sessão (não guardados). Não coberto: patches antes de 2026-10-02; a
paridade de comportamento de M17 fase 2 e da publicação de queries contra a referência.

**Candidatos que não temos, na ordem em que casam com o sintoma (relato do subagente; grau por linha):**

| # | Commit da referência | O que corrige, nas palavras dele | Condição | Aqui |
| --- | --- | --- | --- | --- |
| 1 | `57ed438cdc` (zortos #295, 2026-11-06) | "Nothing ordered a dispatch's writes before the draws of the next render pass"; a barreira antes do dispatch não cobria os argumentos indiretos; o wait-for-idle era um evento sem barreira de memória e nunca rearmado | nenhuma | **não temos; verificado pelo planejador (abaixo)** |
| 2 | `fbc7b11276`, `d65fd98e1a`, `b47e55dbc6` | leitura da CPU em página escrita pela GPU baixa a página na hora ("read traps"), em vez de devolver o que o último fence deixou | título e `EDEN_NX2_PREFLUSH` | não temos; é a concessão C15 de `gpu-contract-inventory.md` (relato) |
| 3 | `d7fd2f283d` (zortos #72) | a operação visível do fence rodava antes de os downloads dele chegarem à memória do jogo | `EDEN_NX2_DOWNLOAD_FENCE` | não temos (`fence_manager.h`, `SignalFence`; relato) |
| 4 | `0c822822c1`, `8f09b0fd90` | o download não pode escrever a cópia antiga da GPU por cima de escrita mais nova da CPU ("the Z-target reticle use values from two frames before") | nenhuma | identificadores ausentes; lógica equivalente não rastreada (relato) |
| 5 | `d603d98bb3` | handle que é endereço de storage buffer liga textura nula | `EXP21` | não temos; já anotado em S16.24 |
| 6 | `759487157e`, `d79572d28a` (Eglantine) | banco de uniformes nativo de 64 KiB com palavras velhas por um quadro ("white flashes in Ocarina of Time") | nenhuma | não temos (relato) |
| 7 | `b4b6240de2`, `115e2dbbe1` | bytes escritos além do alcance provado voltam velhos no próximo upload | `EXP44`/`EXP45` | não temos; achado lateral (b) de 7.9.42 |
| 8 | `8dcd2947a4` | ponteiro carregado que compete com um ponteiro de cbuf pareado ("OoT near foliage") | nenhuma | forma ausente; pode estar coberta por M17 fase 2, não verificado |
| 9 | `d1c00f1206`, `e7c60bdbf2`, `40e67d9b1e` | recompilar o compute nativo quando um slot de ponteiro nulo na tradução passa a estar mapeado | nenhuma | não temos; achado lateral (a) de 7.9.42 |
| 10 | `5df8c96da7`, `93b903987d` | leitura de DMA de macro espera os resultados de query publicados ("leaves and lights flickered") | nenhuma | temos em parte, por mecanismo nosso (o dreno de `macro memory` antes de `ReadMacroMemory`); o caso "pronto mas não publicado" no modo de fence rápido não foi conferido |

Já temos, por mecanismo igual ou nosso (relato): a pausa do contador de oclusão (`5b89a3daf4`), o report de query marcado por
fence (`42a398c3dd`), o gather de comparação de profundidade (`2185d56086`), o clear que cobre o envio (`27226d2568`), M15, M16
e M17. Não se aplicam: os que a própria referência deixou desligados (`INDIRECT_GRID`, `SEM_FAST`), os de upscaler e de
frame generation.

**O candidato 1, conferido no nosso código em `8ab4c474` (verificado):**
- `RasterizerVulkan::DispatchCompute` (`vk_rasterizer.cpp`): o ramo de **dispatch indireto** chama
  `RequestOutsideRenderPassOperationContext` e grava o `DispatchIndirect` **sem barreira nenhuma**; o ramo direto grava
  uma barreira `MEMORY_WRITE` → `MEMORY_READ` de `PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER` para `COMPUTE_SHADER` só.
- `Scheduler::BeginRenderPassImpl` (`vk_scheduler.cpp`): nenhuma barreira antes do `BeginRenderPass`; as únicas do
  scheduler são as de `EndRenderPass`, para as imagens dos attachments. **Nada declara que os draws do render pass
  seguinte leem o que o dispatch escreveu.**
- `RasterizerVulkan::WaitForIdle`: `SetEvent` e `WaitEvents(..., TOP_OF_PIPE, {}, {}, {})` no mesmo evento, sem barreira
  de memória e sem `ResetEvent`.

**Por que casa com o sintoma (hipótese, a mais forte até aqui).** Sem dependência de memória declarada, o Vulkan deixa
indefinido se o draw vê a escrita do compute; em placa de mesa, dispatch e draw consecutivos podem se sobrepor. Com a câmera
parada o compute escreve o mesmo dado a cada quadro e um draw adiantado lê o valor igual do quadro anterior; com a câmera
em movimento ele lê lista de luz ou resultado de culling velho ou pela metade, por um quadro. A piscada apareceu quando a
fase 1 de M17 passou a ligar esses buffers aos draws (antes a cena saía clara demais, sem culling). É também o tipo de
coisa que `AGENTS.md` 5.2 chama de defeito mesmo sem sintoma: funciona por acaso. **O que derrubaria:** a piscada continuar
igual com a barreira ligada (aí os próximos são 3, 2, 6 e 9 da tabela), ou sumir já com a fase 2 e a barreira desligada.

**Fora desta leitura, para a rodada em AMD:** a outra metade do mesmo commit separa em palavras os acessos de 64 e 128 bits
desalinhados em relação ao início do binding, que desloca cores de luz quando `minStorageBufferOffsetAlignment` é 4 (AMD);
aqui o acesso por vetor continua (`emit_spirv_memory.cpp`, `StoragePointer`). Não é item na RTX.

### S16.44 Ordem das escritas de compute no Vulkan: porte próprio do `57ed438cdc`, atrás de política. Desenho curto (planejador, 2026-11-14; classe localizada com desenho por tocar caminho de todo jogo; pré-revisão própria por ordem do usuário, sem revisão do papel revisor)

**Problema:** S16.43, candidato 1 (verificado no código).

**Origem.** `Frizti/Fritchii` `57ed438cdc` (cherry-pick de zortos293/Lichii #295, `18cfe85563`; baseado em mja00/Lichii
`c7b8715240`), metade "vulkan: order compute writes before later draws, indirect reads and idle waits". Porte próprio (toca
o scheduler e o rasterizador de todos os jogos). **Suposição da referência que herdamos:** basta a barreira no começo do
próximo render pass; leitores que não são draw (cópias de download do cache de buffers) ficam com as barreiras que já têm.

**Mecanismo.** Política L4 `compute_write_order=barrier|legacy`, lida uma vez por sessão; padrão **`barrier`**.
1. **Antes de todo dispatch, direto ou indireto:** uma barreira de `PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER` para
   `DRAW_INDIRECT | COMPUTE_SHADER`, `MEMORY_WRITE` → `MEMORY_READ | MEMORY_WRITE` (a referência usa só `MEMORY_READ` no
   destino; aqui entra a escrita, para ordenar também escrita sobre escrita; mesmo custo).
2. **Depois de um dispatch gravado, o próximo render pass começa por uma barreira** `COMPUTE_SHADER` → `ALL_GRAPHICS`,
   `SHADER_WRITE` → `MEMORY_READ | MEMORY_WRITE`, gravada no mesmo comando do `BeginRenderPass`, antes dele. O scheduler
   guarda um bit "há escrita de compute pendente", posto pelo rasterizador ao gravar o dispatch e consumido por
   `BeginRenderPassImpl`. É estado da thread que grava (a de trás); o lambda leva o valor por cópia. O bit atravessa
   `Flush`: a barreira continua devida no próximo command buffer.
3. **`WaitForIdle`:** uma barreira de pipeline dos estágios que ele já lista para `ALL_COMMANDS`, com `MEMORY_WRITE` →
   `MEMORY_READ | MEMORY_WRITE`, no lugar do par de eventos.
Com `legacy`, os três sítios gravam exatamente o que gravam hoje (o ramo indireto sem barreira, o direto com a de hoje,
o render pass sem barreira, o `WaitForIdle` com o evento).

**Decisão pura, com teste.** As máscaras e o bit ficam num cabeçalho puro (`renderer_vulkan/compute_write_order.h`, só
inteiros, sem Vulkan): o modo, `NoteDispatch`, `TakeRenderPassBarrier` (verdadeiro uma vez depois de um ou mais
dispatches; nunca em `legacy`), e as máscaras de estágio e de acesso de cada barreira por modo e por forma de dispatch,
conferidas por `static_assert` contra as constantes do Vulkan no `.cpp` que as usa. Casos: a barreira do render pass sai
uma vez e só depois de dispatch; `legacy` devolve as máscaras de hoje e nenhuma barreira no indireto nem no render pass;
`barrier` devolve as do desenho. Cada caso cai sem o código (mutação dita). Harness existente (o codador procura e diz).

**Estatística (só com `EDEN_BACK_THREAD_STATS`):** na linha da thread de trás, por segundo: barreiras de compute para
gráficos gravadas, dispatches indiretos, e `WaitForIdle`. Serve para ler o volume e para a medida de custo.

**O que não muda.** Tradução de shaders e versões de cache; OpenGL; `query_cache.NotifyWFI` e
`fence_manager.SignalOrdering`; as barreiras de `EndRenderPass` e as do cache de buffers. Nenhum `getenv`.

**Custo.** Por dispatch, uma barreira que o ramo direto já tinha; por render pass que segue um dispatch, uma barreira
(no máximo uma por dispatch: 80 a 110 por quadro no Ocarina, ~215 no Fire Emblem, S16.34); por `WaitForIdle` do jogo,
uma barreira no lugar de dois comandos de evento. Não medido. **A/B devido antes do `main`** (`AGENTS.md` 4.1: o padrão
muda no `dev` porque é correção de imagem): Ocarina e Fire Emblem, `base` contra
`EDEN_POLICY=compute_write_order=legacy` no mesmo dia.

**Não compila na nuvem:** `vk_rasterizer.cpp`, `vk_scheduler.cpp` (só `msvc-check`); nenhum harness grava comandos do
Vulkan. **Windows, o que a rodada mostra:** `compute_write_order = barrier` na linha `[Policy] effective`; a piscada no
ponto de S16.34 com `base` e com `compute_write_order=legacy`; os três contadores novos.

**O que derrubaria:** custo acima do orçamento num jogo de referência (aí o padrão volta a `legacy` e a barreira fica
selecionável, com o item aberto); erro de validação ou `device lost` com a barreira (volta a `legacy` e o desenho é
revisto).

### S16.45 Relato: ordem das escritas de compute no Vulkan, política `compute_write_order` (codador, 2026-11-14; `95fb80f6..d8b71b28`)

```text
Item: S16.44. Commits: `95fb80f6..d8b71b28` (4 commits de código) e o commit deste relato, branch `compute-order` sobre `d9efb4cc`. Relato: `native-shader-gaps.md` S16.45.
Harnesses: policy-harness: 57 casos / 736 asserções (56 / 695 no primeiro commit), -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, scenarios.py verde; storage-cache-harness (inclui back_thread_stats.h): 27 casos, todas as execuções verdes.
Mutações: 22 de 22 novas derrubadas por asserção (17 do cabeçalho, 5 do registro); rodada completa do `policy-harness/mutants.sh` na ponta: 109 de 109 derrubadas, controle 0 de 59, controles do executor 10 classificados corretamente.
msvc-check: `sh tools/msvc-check/run.sh d9efb4cc` na ponta: 9 file(s): 9 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `vk_rasterizer.cpp`, `vk_scheduler.cpp`, `vk_scheduler.h`, `back_thread_stats.cpp` (sintaxe só pelo msvc-check).
Só o Windows confirma: a linha `[Policy] effective` com `compute_write_order=barrier`; nenhum erro de validação nem `device lost`; a piscada no ponto de S16.34 com `base` e com `compute_write_order=legacy`; os três contadores novos; o custo (A/B).
Custo esperado: caminho por dispatch, por render pass depois de dispatch e por `WaitForIdle`, em todos os jogos (Vulkan); medida que falta: A/B Ocarina e Fire Emblem, `base` contra `EDEN_POLICY=compute_write_order=legacy`, no mesmo dia.
Lacunas locais decididas: onde mora o bit e quem guarda o modo (o `Scheduler`); a forma do helper do rasterizador; o harness dos testes do cabeçalho (o `policy-harness`); a linha de estatística como linha nova.
Parei por: fim da entrega.
```

**O que mudou (verificado no diff).**

| commit | o quê |
| --- | --- |
| `95fb80f6` | `renderer_vulkan/compute_write_order.h`, puro (só inteiros): `Mode`, `DispatchForm`, os estágios e acessos com os valores do Vulkan, `DispatchBarrier(mode, form)`, `kRenderPassBarrier`, `WaitForIdleRecipe(mode)` e o `Tracker` (`NoteDispatch`, `TakeRenderPassBarrier`). Testes em `src/tests/video_core/compute_write_order.cpp` (3 casos, máscaras esperadas escritas como números do Vulkan), ligados ao `policy-harness` e ao alvo `tests` |
| `a7e0ce6d` | 13ª entrada do registro L4: `compute_write_order`, `barrier` (padrão; `experimental`, "new default; A/B against legacy owed before main") e `legacy` (`compat`); `Snapshot::compute_write_order_barrier`; caso em `policy.cpp`; `env-switches.md` |
| `e901b647` | os três sítios: `RasterizerVulkan::DispatchCompute` (helper `RecordDispatchBarrier` antes do dispatch direto e do indireto; `Scheduler::NoteComputeDispatch` depois de gravar cada um), `Scheduler::BeginRenderPassImpl` (toma o bit e grava a barreira no mesmo comando do `BeginRenderPass`, antes dele), `RasterizerVulkan::WaitForIdle` (barreira de pipeline em `barrier`, o par de eventos em `legacy`). `static_assert` das constantes do cabeçalho contra `VK_*` nos dois `.cpp`, e da receita `legacy` do dispatch direto contra as máscaras de antes |
| `d8b71b28` | três contadores em `BackStats::Shared` e uma linha nova no relatório |

**Onde mora o bit (decisão local, verificada no modelo de gravação).** `Scheduler::Record` é chamado pela thread que grava
(a de trás); os lambdas rodam no worker. O estado `state` (render pass atual) já é da thread que grava, sem lock, e
`BeginRenderPassImpl` roda nela (chamado por `RequestRenderpass` e `RealizeDeferredClear`). O bit é um membro do
`Scheduler` ao lado de `state` (`ComputeWriteOrder::Tracker compute_write_order`), posto por `NoteComputeDispatch` (o
rasterizador, na mesma thread) e tomado em `BeginRenderPassImpl`; o lambda leva o `bool` por cópia. `Flush` e
`SubmitExecution` não tocam nele (a barreira continua devida no command buffer seguinte, e uma barreira de pipeline ordena
contra tudo o que veio antes na ordem de submissão da fila). O modo é lido uma vez de `Core::Policy::Session()` no
construtor do `Scheduler`; o rasterizador o pede ao scheduler (`ComputeWriteOrderMode`), sem segunda leitura.

**Sítios que gravam dispatch, procurados (`grep` de `Dispatch(` e `DispatchIndirect(` em `renderer_vulkan/`):**
- `vk_rasterizer.cpp`, `DispatchCompute`: os dois que a política trata.
- `vk_compute_pass.cpp`: `Uint8Pass::Assemble`, `QuadIndexedPass::Assemble`, `ConditionalRenderingResolvePass::Resolve`,
  `QueriesSegmentSumPass::Run`, `QueriesPrefixScanPass::Run`, `ASTCDecoderPass::AssembleInto`,
  `BlockLinearUnswizzle3DPass::UnswizzleChunk` gravam a sua barreira depois do dispatch; `BcEncoderPass::Encode` não, mas o
  chamador (`vk_texture_cache.cpp`, depois de `bc_encoder_pass->Encode`) grava `COMPUTE_SHADER` → `TRANSFER`,
  `SHADER_WRITE` → `TRANSFER_READ`. Nenhum foi mudado e nenhum põe o bit.
- `present/lsfg_*.cpp` e `vk_turbo_mode.cpp`: command buffers próprios, fora do scheduler. Não mudados.
- Não há fallback de mesh que grave dispatch.

**Achado lateral (fora do escopo, não mudado):** `BlitImageHelper` (`blit_image.cpp`, `BlitColor` e a cópia de
profundidade/stencil) abre render pass **dentro do próprio comando** (`BeginRenderPass` local), sem passar por
`BeginRenderPassImpl`; esses render passes não recebem a barreira de compute para gráficos nem consomem o bit. A
referência tem o mesmo buraco. Se a fonte de um blit for imagem escrita por compute logo antes, a leitura dele continua
sem dependência declarada (hipótese; sem ocorrência conhecida). Fica para o planejador.

**Validade das máscaras (conferida contra a especificação, sem camada de validação na nuvem).** `MEMORY_READ` e
`MEMORY_WRITE` valem com qualquer estágio; `SHADER_WRITE` com `COMPUTE_SHADER`; as barreiras de dispatch e de render pass
são gravadas fora de render pass (depois de `RequestOutsideRenderPassOperationContext`, e antes do `BeginRenderPass`). A
barreira do `WaitForIdle` usa como origem os mesmos estágios que o `SetEvent`/`WaitEvents` já usavam (inclusive geometria,
tesselação e transform feedback condicionado ao suporte): não traz VUID de estágio que o código de antes não tivesse. O
wrapper troca para `vkCmdPipelineBarrier2` quando existe, convertendo as máscaras como em toda barreira do backend.

**Testes e mutações.** Casos novos (`[policy-pure]`): "the render pass barrier comes once, and only after a dispatch",
"legacy records what the backend recorded before S16.44", "barrier records the masks of the design" (cabeçalho), e
"policy compute_write_order: barrier by default, legacy selectable, said in the effective line; no alias" (registro). As
linhas efetivas esperadas dos outros casos passam a terminar em `, compute_write_order=barrier (origin: default;
experimental: new default; A/B against legacy owed before main; boundary: process)`. Mutações novas em
`tools/policy-harness/mutants.py`: 17 do cabeçalho (`cwo-*`: o bit não é limpo, o modo ignorado, a barreira sem dispatch,
o `NoteDispatch` perdido, o teste de modo invertido, barreira no indireto em `legacy`, `legacy` alargado, sem
`DRAW_INDIRECT`, destino só leitura (o da referência), `GRAPHICS_COMPUTE_TRANSFER` sem `TRANSFER`, valor de estágio errado,
acesso de origem e estágio de destino do render pass, render pass sem barreira, `WaitForIdle` com evento em `barrier` e sem
evento em `legacy`, destino do `WaitForIdle` só leitura), cada uma derrubada por asserção (rodada isolada no primeiro
commit: 17 de 17, controle 0 de 58); 5 do registro (`compute-order-*`), 5 de 5 (controle 0 de 59).

**Estatística nova (texto exato, uma linha nova depois de `Native storage bindings (7.9.2)`, só com
`EDEN_BACK_THREAD_STATS`):** `Compute write order (S16.44): compute-to-graphics barriers recorded {:.0f}/s; indirect
dispatches recorded {:.0f}/s; WaitForIdle calls {:.0f}/s`. A primeira conta as barreiras que `BeginRenderPassImpl` grava
(zero com `legacy`); a segunda, os dispatches indiretos gravados (os dois modos); a terceira, toda chamada de
`WaitForIdle` (os dois modos). Nenhum texto existente do relatório mudou.

**O que continua rodando com as estatísticas desligadas (custo, `AGENTS.md` 5.10), por modo `barrier`:** por dispatch, a
escolha da receita (um ramo sobre o modo guardado), um `Record` da barreira (o direto já tinha um; o indireto ganha um) e
a escrita do bit; por `BeginRenderPassImpl`, um teste e uma escrita do bit, um `bool` a mais no lambda e, depois de
dispatch, uma barreira; por `WaitForIdle`, uma barreira no lugar de dois comandos de evento; três testes de
`BackStats::Enabled()`. Na GPU, as barreiras serializam compute e gráficos onde antes podiam se sobrepor: é aí que pode
estar o custo, e só o A/B diz. Em `legacy`, os mesmos testes de CPU e os comandos de antes.

**Suposições herdadas da referência.** Basta a barreira no começo do próximo render pass; leitores que não são draw (cópias
de download do cache de buffers, blits do `BlitImageHelper`) ficam com as barreiras que já têm. A barreira do render pass
tem como origem só `COMPUTE_SHADER` (as escritas de transferência continuam ordenadas pelas barreiras do cache de buffers e
pela barreira de antes do dispatch).

**Não rodou.** Windows (nada disto foi compilado pelo MSVC nem rodou com a camada de validação); nenhum harness grava
comandos do Vulkan, então a fiação dos três sítios só foi conferida por leitura e pelo `msvc-check`; os outros harnesses
(nenhum cobre `vk_rasterizer.cpp` nem `vk_scheduler.cpp`).

**Para `tools/README.md` e `AGENTS.md` 6 (texto sugerido; o codador não edita o `AGENTS.md`):** na linha "Políticas
(L4)", acrescentar depois do comando: "também os casos puros de `renderer_vulkan/compute_write_order.h`
(`src/tests/video_core/compute_write_order.cpp`, S16.44; não cobre a gravação no rasterizador nem no scheduler)".

### S16.46 Ordem das escritas de compute: leitura do planejador e integração no `dev` (planejador, 2026-11-14; `95fb80f6..980fc262`)

- **Integrado por `--ff-only`** (o `dev` não tinha andado; SHAs do relato S16.45 valem como estão). Ponto de build: `980fc262`.
- **Conferido pelo planejador (verificado, lido no diff de `e901b647` e `d8b71b28`):** no modo `legacy` os três sítios gravam
  o que gravavam (a receita do dispatch direto é igual às máscaras antigas por `static_assert`; o ramo indireto não grava
  barreira; o `WaitForIdle` usa o par de eventos; `TakeRenderPassBarrier` devolve falso); o bit é membro do `Scheduler`,
  lido e escrito só por quem chama `Record`, e o comando leva a cópia; a ordem do inicializador do construtor bate com a
  das declarações (C5038); o padrão "cabeçalho de inteiros com `static_assert` contra `VK_*`" já existe em código que o MSVC
  do usuário compilou (`upload_reorder_flow.h` em `vk_buffer_cache.cpp` e `vk_scheduler.cpp`, `7dc0cfc8`); os contadores só
  somam com as estatísticas ligadas. Rodado por ele: `msvc-check` sobre `d9efb4cc` (9 de 9 conferidos, 0 achados) e sobre a
  faixa do build inteira `7dc0cfc8..980fc262` (**34 de 34 conferidos, 0 achados**); `policy-harness/run.sh` verde.
  Contagens de casos e as 109 mutações: do relato.
- **Aceito como está:** a escrita no destino da barreira do dispatch (desvio dito no desenho); os passes internos de
  `vk_compute_pass.cpp` com as barreiras próprias, sem pôr o bit.
- **Achado lateral, aberto, sem ocorrência conhecida (do relato):** `BlitImageHelper` abre render pass dentro do próprio
  comando, sem passar por `BeginRenderPassImpl`; esses passes não recebem a barreira nem consomem o bit (o próximo render
  pass comum a recebe). Igual na referência. Entra só se um blit ler dado que um compute acabou de escrever.
- **Sem parecer do papel revisor** (`inbox/reviewer.md`, item 23). **A/B devido antes do `main`** e o que a rodada mostra:
  `windows-pending.md`, primeira linha.

### S16.47 Parecer dos diffs integrados e de compute_write_order sobre `84d19a3` (revisor, 2026-11-14)

**Veredito:** código das peças S16.17/21/26/28/30/33/38/45 `aprovado`, exceto M17 (parecer 7.9.53).
A ferramenta de prova da reestruturação fica **`bloqueado` por S16-B1**. Aprovação de código não encerra a
reestruturação inteira enquanto sua prova ainda puder aceitar execução incompleta.

- **[B] S16-B1: `proof.sh` dá sucesso depois de falha do analisador.** (Verificado)
  `tools/native-lowering-diff/proof.sh:29` perde o retorno de `hash` no pipeline com `sort`; linhas 30–37
  aceitam qualquer quantidade positiva e podem anunciar igualdade de dois arquivos parciais. Controle dirigido
  pelo `CXX` do próprio script: executável imprime uma linha e sai 42; geração sai 0 e comparação sai 0,
  `EQUAL to the baseline`, com apenas um dos 12 modos. **Fecha quando:** falha do produtor da prova é recusada
  explicitamente, nenhuma prova parcial é publicada/aceita, há conferência de completude dos modos por programa
  e testes do wrapper distinguem sucesso, falha depois de saída parcial e entrada vazia. Conferir a mesma perda
  em `modes.sh` no delta. Não exige repetir corpus sem suspeita de integridade dos artefatos existentes.
- **Lowering/guardas, leitura favorável:** `Program` por passe e `Context` por instrução; despacho com duplicata
  recusada em compilação; modo de forma explícito; declaração de operandos alimenta decisão e reescrita; `Reg`
  recusa campo ausente e span na reserva; guardas de SHFL/SUST/M18 não emprestam formas não provadas; epílogo
  confere erro adiado inclusive em `Finished`. M15 protege dados do ISBEWR. A regra de cache foi aplicada pelo
  planejador depois da corrida G. Os hashes por commit e corpus capturado são relato, não prova formal universal.
- **H2a/H3/M-2 e M16:** contadores são por tradução; não afirmam leitura executada de OpUndef. Compute sem
  subgrupo recusa; dobras IMul por 0/1 e metades só na aritmética correta e respeitando usuários de flags.
- **Host/fatos e leitor de cache:** mapeamento da réplica com limites declarados (Vulkan ≥1.3 e ramo NVIDIA);
  cache lido como dados, com tamanhos/versão conferidos e recusa explícita. Não equivale a emulação das APIs.
- **Chaves de bissecção, aprovadas por leitura:** alias-copy upload, instance-loop e depth-compare guardam a
  escolha ao construir o dono, sem nova leitura de política por draw; padrão preservado. O modo de upload
  conserva o clear cobridor. Casos e mutações de S16.38 conferidos no relato.
- **compute_write_order, desenho e diff aprovados por leitura:** máscaras compatíveis com os estágios usados;
  comandos fora do render pass; lambdas levam receitas e bit por valor. Bit sobrevive à troca de command buffer,
  consumido no começo do próximo render pass. Indireto ganha dependência para DRAW_INDIRECT; WFI mantém NotifyWFI
  e SignalOrdering. `legacy` conserva as receitas antigas. Casos 57/736 e 109 mutações do relato, não repetidos.
- **[D] S16-D4:** custo de barreiras por dispatch/render pass é de primeira classe: A/B Ocarina e FE contra
  `legacy`, antes do `main`, já previsto em `windows-pending.md`. Nuvem não demonstra impacto nem resolve piscada.
- **[D] S16-D5:** retirada a generalização do achado lateral do BlitImageHelper de S16.45/46. (Verificado) o BlitColor de
  `ImageView` vai a `BlitImpl`, e `Convert`/`ConvertDepthStencil` usam `RecordShaderReadBarrier` e
  `RequestRenderpass`; a barreira própria inclui COMPUTE_SHADER/SHADER_WRITE. O overload de imagem bruta
  (`blit_image.cpp`, BlitColor de VkImage) abre pass local e sua transição não inclui SHADER_WRITE: é o caminho
  a investigar se receber imagem de compute. Não afirmar que todo blit/conversão de profundidade tem o buraco.
  Downloads comuns têm a barreira GRAPHICS_COMPUTE_TRANSFER→TRANSFER no runtime de buffers.
- **[D] S16-D6:** `native_form_bits=warn` mantém semântica não provada para bits desconhecidos, como mitigação
  declarada; preservar log/modo `refuse` e não chamar paridade do corpus de cobertura de formas ausentes.
- **[D] S16-D7:** sem `EDEN_NATIVE_HOST_FACTS`, o caso oculto ainda escolhe host escrito à mão diferente da RTX.
  Para evidência da máquina, manter a variável explícita; R3 no `tempo` elimina a duplicação, mas não está no `dev`.
- **Fora do diff:** consulta aos blocos do `tempo` trouxe R1-B1/R5-B1 (`architecture-plan.md` 12.6.11).
  Não são defeitos de `compute_write_order` nem justificam bloquear sua rodada Windows.

**Rodou:** sonda nova do wrapper de prova (saída parcial + erro), sem repetir tradução; receitas e saídas em
`history/reviewer-2026-11-14.md` 2.2. **Não rodou:** corpus, provas por commit, mutantes, sanitizers, SPIR-V,
MSVC, driver ou jogo já relatados/fora da nuvem. Scheduler/rasterizador só lidos. Próximos ids: S16-B2/D8.


### S16.48 S16-B1: fechamento do planejador, a prova recusa produtor falho e saída parcial (planejador, 2026-11-14; sobre `c6fb0b1`)

- **Problema (verificado):** `tools/native-lowering-diff/proof.sh` manda a saída de `hash` por um pipe a `sort`; o
  `sh` só vê o retorno do `sort`. Depois disso o script aceita qualquer número positivo de programas e compara com a
  base sem conferir se uma das duas está completa. `modes.sh` tem o mesmo pipe nas duas execuções de `hash`. A sonda do
  revisor (`history/reviewer-2026-11-14.md` 2.2) é relato dele; o planejador conferiu a causa por leitura.
- **Decisão:** o [B] é aceito, sem contestação. As provas já guardadas não são refeitas: não há suspeita sobre elas (o
  parecer também não pede).
- **Mecanismo, em `proof.sh`:** (1) `hash` escreve num arquivo temporário dentro de `$out`; retorno diferente de 0 é
  erro (saída 2, com o retorno dito) e o arquivo de digests **não é criado nem substituído**. (2) Só depois o `sort`, e
  o arquivo final aparece por `mv`, depois das conferências. (3) Completude: o conjunto de modos tem de ser o que
  `hash.cpp` produz (12; o número e os nomes vêm de uma fonte só, de preferência do próprio `hash`, não de uma segunda
  lista escrita à mão no script) e **todo programa tem todos os modos, uma linha cada**; senão saída 2, com o primeiro
  programa incompleto. (4) Com base: a base passa pela mesma conferência de completude antes do `cmp`; base ilegível,
  vazia ou parcial é saída 2, nunca `EQUAL` nem `DIFFERENT`. (5) Dump sem programa nativo continua saída 2.
- **`modes.sh`:** as duas execuções de `hash` e a de `cfg_cmp` falham o script quando o processo falha (sem pipe que
  esconda o retorno). É ferramenta de investigação, sem conferência de modos; só a propagação do erro.
- **Não muda:** o formato das linhas e o digest (`hash.cpp` só ganha o que a completude precisar, sem tocar o que as
  linhas dizem: uma base antiga continua comparável); os códigos de saída 0, 1 e 2 e o que significam.
- **Testes:** `tools/native-lowering-diff/proof_tests.sh` (ao lado de `leak_tests.sh`, mesmo estilo), com um `CXX`
  substituto que instala um `hash` de roteiro, como na sonda do revisor: sucesso completo (0); falha depois de saída
  parcial (2, arquivo de digests inexistente e o anterior intacto); saída vazia com retorno 0 (2); um programa sem um
  dos modos (2); modo repetido (2); base parcial contra geração completa (2); base completa e diferente (1); base igual
  (0). Mutações, cada uma derrubando ao menos um caso: voltar o pipe; tirar a conferência de completude; tirar a
  conferência da base. Entra em `tools/README.md` e em `docs/code-index.md` no mesmo commit.
- **Validação:** uma execução real de `proof.sh` sobre o zip, contra uma base gerada na mesma árvore, para mostrar que o
  corpus verdadeiro passa pela conferência (programas, modos e linhas no relato). Sem Windows.
- **Pare se:** a completude exigir mudar o formato das linhas de `hash.cpp`.

### S16.49 Relato: a prova do lowering recusa produtor falho e saída parcial, S16-B1 (codador, 2026-11-14; `c8b4e9f..5f52e5a`)

Um commit (`5f52e5a`), pelo fechamento S16.48. Classe localizada; o formato das linhas de `hash.cpp` não mudou (a condição
"Pare se" não valeu).

- **O que mudou (verificado):** `tools/native-lowering-diff/proof.sh`: (1) `hash` escreve num arquivo de `$out` e o seu
  retorno é lido; diferente de 0 é saída 2, dizendo o retorno, e o arquivo de digests não é criado nem substituído; (2) o
  `sort` vem depois e o arquivo final aparece por `mv` só depois das conferências; (3) completude: o conjunto de modos vem de
  `hash --modes` e todo programa tem todos os modos, uma linha cada (modo repetido, modo desconhecido, linha malformada e
  programa incompleto são saída 2, com o primeiro programa incompleto); (4) a base é conferida do mesmo jeito antes de tudo
  (ilegível, vazia ou parcial é saída 2, nunca `EQUAL` nem `DIFFERENT`); (5) dump sem programa nativo continua saída 2.
  `hash.cpp`: `ForEachMode` é a lista única dos 12 modos, percorrida pelo laço do lowering e por `--modes`; as linhas
  impressas e a ordem não mudaram. `modes.sh`: as duas execuções de `hash` deixaram o pipe (`hash > arquivo`, depois
  `sort`); a de `cfg_cmp` já redirecionava para arquivo e fica como estava. Novo: `proof_tests.sh`; `tools/README.md` e
  `docs/code-index.md` atualizados, `python3 -I tools/code-index/code_index.py --check`: 271 arquivos, 0 problemas.
- **Testes (`proof_tests.sh`, 15 casos, todos passam):** `CXX` substituto instala um `hash` de roteiro (`--modes` lista A, B,
  C; num dump imprime um texto fixo e sai com um retorno fixo). Sucesso completo, sem base (0), com base igual (0) e com base
  diferente (1); falha depois de saída parcial (2, sem arquivo) e com um arquivo anterior (2, o anterior intacto); falha
  depois de saída completa (2); saída vazia com retorno 0 (2); programa sem um modo (2); modo repetido (2); modo que o
  `hash` não lista (2); mesma contagem de linhas com modos errados (2); base parcial (2); base vazia (2); base inexistente
  (2); base completa com menos programas (1, é base válida e diferente). Todo caso de recusa confere que o `stdout` não
  anuncia `programs:`, `EQUAL` nem `DIFFERENT`.
- **Mutações (verificadas, cada uma em cópia de `proof.sh` na mesma pasta, apagada depois):** (a) voltar o pipe de `hash` com
  `cat`: derruba 1 caso, "failure after complete output" (a saída parcial sozinha ainda é pega pela completude, que é uma
  segunda barreira); (b) tirar a conferência de completude dos digests: derruba 4 casos (programa sem modo, modo repetido, modo
  desconhecido, mesma contagem de linhas); (c) tirar a conferência da base: derruba 2 casos (base parcial, base vazia). 3 de 3
  derrubadas por asserção do próprio roteiro (código de saída ou arquivo errado); o controle sem mutação passa 15 de 15.
- **Corpus real (medido):** `docs/dumps/shaders.zip` extraído fora do repositório; o `proof.sh` **antigo** (`c8b4e9f`) gerou a
  base: `programs: 3202, modes: 12, lines: 38424, accepted lines: 37384`, `sha256 6e5bad16...5121f`. O novo, com essa base:
  mesmos números e **`EQUAL to the baseline`**, saída 0, o mesmo `sha256`; uma segunda geração do novo contra a primeira, também
  `EQUAL`. Isto mostra que o corpus verdadeiro passa pela conferência de completude (3202 programas x 12 modos = 38424
  linhas, uma cada) e que a mudança em `hash.cpp` não alterou nenhuma linha. Com `LOWERING_REPORT=1` e
  `LOWERING_FORM_BITS=warn` a mesma contagem (3202/12/38424), sem base. Árvores: a antiga e a nova diferem só no passe de
  storage e nos caches, que o lowering não lê; é a prova da ferramenta, não do lowering.
- **msvc-check:** a mesma execução de 7.9.55 (`sh tools/msvc-check/run.sh c8b4e9f`, 0 achados); `hash.cpp` e os scripts não
  são C++ de `src/`, a ferramenta não os cobre; `hash.cpp` compilou com g++ 13 nas execuções acima.
- **Não rodou:** `modes.sh` inteira (monta o harness de IR e o `cfg_cmp`, minutos; só `sh -n` e leitura, a edição é a troca de
  dois pipes por redirecionamentos, a propagação de erro vem do `set -eu` e não tem teste próprio); `leak_tests.sh` e as
  outras ferramentas da pasta não foram tocadas. Sem Windows. Não refiz as provas guardadas, como o fechamento manda.
- **Só o Windows confirma:** nada; a ferramenta é de nuvem.
- **Custo esperado:** nenhum caminho do emulador tocado.
- **Lacunas locais decididas:** a lista de modos é a função `ForEachMode` em `hash.cpp` (sob `LEGACY_WORDS` não existe:
  `--modes` fica de fora desse modo, que o `modes.sh` usa e que não precisa dela); a base é conferida **antes** de gerar
  (uma base ruim não custa a execução); o caso "base com menos programas" é saída 1 e não 2, porque uma base completa com
  outro conjunto de programas é uma base válida, só diferente; `proof_tests.sh` aceita um `proof.sh` alternativo como
  argumento para as mutações (a cópia mutada tem de estar na pasta da ferramenta, que acha o `hash.cpp` pelo próprio
  caminho).
- **Parei por:** fim da entrega.

### S16.50 Parecer do delta da prova e da identidade da referência (revisor, 2026-11-14; `9fb206d`)

**Veredito:** **S16-B1 fechado**; o delta `f3b3b80` cumpre S16.48 quanto a retorno do produtor, completude e recusa da
base parcial. A ferramenta continua `bloqueado` pelo **novo S16-B2 (tardio)** abaixo. Lowering não mudou neste delta.

(Verificado por leitura) `hash.cpp::ForEachMode` é consumido pela enumeração e execução; `proof.sh` grava a saída do
produtor separada do sort, confere seu status e os modos por programa, e confere a base antes de executar. `modes.sh`
também retém o status. As 15 execuções, 3 mutações e o corpus 3.202 × 12 = 38.424 linhas de S16.49 são coerentes com o
diff; foram conferidos, não repetidos. Isso encerra o erro de S16-B1, não os demais contratos da ferramenta.

- **[B] S16-B2 (tardio): a publicação destrói a referência que será comparada.** (Verificado)
  `proof.sh:78` move `digests.new` para o segundo argumento antes do `cmp` com o terceiro (85–87). Nenhuma guarda
  exige que os argumentos designem arquivos diferentes. `proof.sh dump base.txt base.txt`, com base válida e
  saída nova diferente, substitui a base e depois compara o arquivo consigo mesmo: **retorno 0, EQUAL**. O produtor
  não falhou e todos os modos estão completos. Controle com nomes distintos: retorno 1, DIFFERENT, referência intacta.
  É violação da prova diferencial por ordem entre ler a referência e publicar o resultado, não falta de cobertura
  do lowering. A versão antiga já tinha a mesma ordem; a revisão anterior não a pegou, portanto achado tardio.
- **Fecha quando:** o comparador usa os bytes da referência anterior à publicação, inclusive se saída e referência
  forem o mesmo arquivo por caminho igual, normalizado ou link simbólico. Pode recusar a colisão ou comparar uma
  referência preservada; não pode anunciar igualdade por substituir a base. Teste dirigido do wrapper com produtor
  completo, digests diferentes e arquivo coincidente deve recusar ou devolver diferença, e falhar ao retirar a proteção.
  Preservar sucesso/base igual, diferença com arquivos separados e os casos de S16-B1; não pede repetir corpus.

**Rodou:** só a nova sonda de identidade, script real com CXX de controle como o harness existente: nomes diferentes
retornam 1; mesmo nome retorna 0 indevido e a base muda. **Não rodou:** testes/mutações/corpus já relatados, lowering,
backend, MSVC, GPU ou jogo. Receita e limites: `history/reviewer-structure-2026-11-14.md` 4.1. Próximos ids: S16-B3/D8.

### S16.51 S16-B2: fechamento do planejador, a referência da prova não é tocada pela publicação (planejador, 2026-11-14; sobre `356fbfd`)

- **Problema (verificado):** `tools/native-lowering-diff/proof.sh` publica o arquivo de digests (`mv`) antes do `cmp`
  com a base e não exige que os dois caminhos sejam arquivos diferentes; com o mesmo arquivo, a base é substituída e
  comparada consigo mesma. A sonda do revisor (`history/reviewer-structure-2026-11-14.md` 4.1) é relato dele.
- **Decisão:** aceito sem contestação, com as duas proteções, porque cada uma cobre o que a outra não cobre.
- **Mecanismo:** (1) **colisão recusada:** se o arquivo de saída e a base designam o mesmo arquivo (caminho igual,
  caminho normalizado, link simbólico ou link físico), saída 2 antes de rodar o `hash`, sem tocar em nada; a
  comparação é por identidade do arquivo, não por texto do caminho. (2) **comparar antes de publicar:** o `cmp` e o
  `diff` usam o arquivo novo ainda na pasta de trabalho contra a base; só depois vem o `mv`. O arquivo de saída é
  publicado nos dois resultados (igual e diferente), como hoje.
- **Não muda:** os códigos de saída, as mensagens `EQUAL`/`DIFFERENT`, o formato, o que S16.48 fechou.
- **Testes:** casos novos em `proof_tests.sh`: saída igual à base por caminho idêntico, por caminho com `./` e `..`, por
  link simbólico e por link físico, todos com produtor completo e digests diferentes: saída 2 e a base intacta byte a
  byte; os 15 casos existentes continuam passando. Mutações: tirar a recusa da colisão derruba os quatro; voltar o `mv`
  para antes do `cmp` é derrubado por um caso que confere a ordem (se nenhum caso existente a distinguir com arquivos
  separados, o relato diz que essa proteção é só por leitura, sem inventar caso que não a exercite).
- **Pare se:** a identidade de arquivo não for testável de forma portátil no `sh` do harness.

### S16.52 Relato: S16-B2, a prova não substitui a referência (codador, 2026-11-14; `8b00cd2..8b7166f`, mais o commit deste relato)

- **O que mudou:** `tools/native-lowering-diff/proof.sh` recusa (saída 2, antes do `mkdir`, do build e do `hash`, sem tocar em nada) quando o
  arquivo de saída e a base são o mesmo arquivo: a identidade vem de `[ a -ef b ]` (dispositivo e inode, segue link simbólico), então
  cobre caminho igual, normalizado, link simbólico e link físico. O `cmp` e o `diff` agora usam `digests.new` ainda na pasta de
  trabalho; o `mv` vem depois, nos dois resultados, e as mensagens, o formato e os códigos de saída são os de antes (o texto do `diff`
  é guardado e impresso depois do `sha256`, na mesma ordem de antes). O `-ef` funciona no `sh` do harness (dash), então a condição "Pare se" não se aplicou.
- **Procurado antes de construir:** `docs/code-index.md` e `tools/README.md` apontam `proof_tests.sh` como o teste do `proof.sh`; ampliado, sem arquivo novo.
- **Testes:** `proof_tests.sh` passou de 15 para 20 casos: saída igual à base por caminho idêntico, por caminho com `./` e `..`,
  por link simbólico e por link físico (produtor completo, digests diferentes da base: saída 2, nenhum veredito no stdout, base
  igual byte a byte à cópia), e um caso com arquivos separados que confere saída 1, base intacta e arquivo de saída publicado com a
  saída nova. Os 15 antigos passam sem mudança.
- **Mutações:** (1) sem a recusa (a guarda vira `if false`): derruba os quatro casos de identidade (os dois de caminho porque a
  base mudava e a saída ainda dizia 1; os de link porque a saída era 1 no lugar de 2); (2) voltar o `mv` para antes do `cmp`, com a
  recusa mantida: **nenhum caso derruba** (20 de 20 passam). Com a recusa ligada, publicar antes ou depois só é distinguível com
  arquivos coincidentes, que a recusa já barra; com arquivos separados o resultado é o mesmo. Essa proteção é, portanto, **só por
  leitura**; não inventei caso que não a exercite. (3) Ordem antiga e sem recusa (o `proof.sh` de antes): derruba os quatro casos, os
  dois de caminho com saída 0 (EQUAL indevido, o defeito do revisor) e os de link com saída 1.
- **Não rodou:** build real do `hash.cpp`, o corpus de 3.202 programas e o `msvc-check` (só `sh`); as mutações e o corpus de S16.49 não foram repetidos.

### S16.53 Parecer do delta de S16-B2 sobre `d1930fc` (revisor, 2026-11-14)

**Veredito:** `bloqueado`. **S16-B2 continua aberto**, com o caso de alias dos temporários abaixo. Caixa 26,
`8b00cd2..8b7166f`, fechamento S16.51, relato S16.52. Não é um terceiro bloqueante sobre o mesmo requisito.

- **Parte atendida (verificado por leitura):** a recusa `-ef` antes do build cobre os quatro aliases entre saída final
  e referência; `cmp`/`diff` precedem o `mv` final e conservam a publicação da diferença. Os 20 casos relatados e suas
  mutações são coerentes; a proteção adicional de ordem é, como dito, por leitura com a guarda ligada. Não se exige
  teste que distinga duas ordens quando a guarda já torna o contraexemplo inalcançável.
- **[B] S16-B2, delta incompleto: a referência ainda pode ser o temporário que o próprio comparador sobrescreve.**
  (Verificado) `proof.sh:32` só confere o segundo argumento contra o terceiro. Com base em
  `$LOWERING_PROOF_OUT/digests.new` e saída final em outro arquivo, não há colisão entre os argumentos; a base válida
  passa em 75–78. O `sort ... > "$out/digests.new"` (86) a substitui antes do `cmp` (93), que compara o arquivo consigo
  mesmo. Depois o `mv` remove o caminho da base. **Sonda no script real:** produtor completo de modos A/B/C, digest novo
  de uns e referência de zeros; controle com base externa à pasta retorna **1**, DIFFERENT, base preservada; base em
  `build/digests.new` retorna **0**, EQUAL, e a referência deixa de existir. O CXX substituto é o mecanismo já usado por
  `proof_tests.sh`; não executou lowering nem repetiu os 20 casos existentes.
  **Fecha quando:** a referência é preservada e os bytes comparados são os anteriores a qualquer escrita da ferramenta,
  inclusive aliases dos artefatos de trabalho, não só da saída final. Pode recusar colisões ou isolar/preservar os
  artefatos; a escolha é do implementador. Cobrir o caso acima, aliases por links/caminho e os demais arquivos fixos
  escritos/apagados na preparação (`hash`, `modes.txt`, `digests.raw` e `digests.new`): nenhuma referência pode ser
  destruída antes da guarda. O teste de alias do temporário deve falhar ao retirar a proteção, mantendo os casos de
  S16-B1 e os aliases da saída final. Sem pedido de corpus novo.
- **Fora do diff:** nada novo no lowering ou em código de produto.

**Rodou:** duas chamadas dirigidas do wrapper com produtor completo controlado: controle 1/base intacta, alias interno
0/EQUAL/base removida. Logs e receita em `/tmp/vibeden-review-proof-staging/` (`separate.log`, `temporary_alias.log`).
**Não rodou:** suíte/corpus/mutações já relatados, build real de hash, MSVC, GPU ou jogo. Próximos ids: S16-B3/D8.

### S16.54 S16-B2, segundo fechamento: os artefatos de trabalho da prova ficam numa pasta que não existia (planejador, 2026-11-14; sobre `516f817`)

- **O que faltou em S16.51 (erro do fechamento, não do codador):** a proteção foi pedida só entre o arquivo de saída e a
  referência. A ferramenta também escreve e apaga arquivos de nome fixo na pasta de trabalho (`hash`, `modes.txt`,
  `digests.raw`, `digests.new`), e uma referência que seja um deles é destruída antes da comparação (verificado em
  `proof.sh`: o `rm -f` do `hash`, as três escritas e o `mv`; a sonda do parecer S16.53 é relato do revisor).
- **Mecanismo (isolar, não enumerar):** (1) todo artefato de trabalho de uma execução vai para uma **pasta nova, criada
  pela própria execução** dentro de `$out` (`mktemp -d`), e é removida no fim, em qualquer saída (`trap`). Um arquivo
  que já existe, que é o que uma referência tem de ser, não pode estar numa pasta que ainda não existia: a proteção vale
  para qualquer artefato de hoje e para os que forem acrescentados, sem lista de nomes. (2) Nenhuma escrita nem
  remoção acontece em `$out` fora dessa pasta; em particular some o `rm -f "$out/hash"`. (3) A recusa `-ef` entre saída
  e referência fica como está (S16.51), e a referência continua conferida (legível, completa) antes de qualquer
  escrita. (4) O codador confere se algum script ou doc lê `$LOWERING_PROOF_OUT/hash` ou outro artefato depois da
  execução (o planejador só achou `proof.sh` e `proof_tests.sh`) e ajusta o que depender disso, dizendo no relato.
- **Não muda:** saídas, mensagens, formato, os 20 casos.
- **Testes:** em `proof_tests.sh`, referência válida colocada em cada um dos quatro nomes fixos antigos dentro da
  pasta de trabalho, mais um alias por link simbólico e um por caminho normalizado para um deles, com produtor completo
  e digests diferentes: o resultado é o de uma referência qualquer (saída 1, `DIFFERENT`) e a referência fica intacta
  byte a byte. Mutação: voltar os artefatos para nomes fixos em `$out` derruba esses casos. Um caso confere que a
  pasta da execução não sobra depois de sucesso, de diferença e de erro.
- **Pare se:** `mktemp -d` não estiver disponível no `sh` do harness de forma portátil.


### S16.55 Relato: S16-B2, os artefatos de trabalho da prova numa pasta criada pela execução (codador, 2026-11-14; `4c1a82d..a4a468e`, o ponto de S16-B2 é `0057505`)

- **O que mudou:** `tools/native-lowering-diff/proof.sh` cria, logo depois do `mkdir -p "$out"`, uma pasta nova com
  `mktemp -d "$out/run.XXXXXX"` e a remove em qualquer saída (`trap` em `EXIT`, e `INT`, `TERM`, `HUP` saem com 130, 143 e 129
  para o `EXIT` rodar). O `hash`, `modes.txt`, `digests.raw` e `digests.new` vão para ela; o `rm -f "$out/hash"` sumiu e nada
  é escrito nem removido em `$out` fora dela. A recusa `-ef` e a conferência da referência (legível, completa) ficam como
  estavam; como a conferência precisa do `hash --modes`, ela continua depois do build, e o que garante a ordem é a pasta nova
  (nada que possa ser referência é escrito antes). Mensagens, formato e códigos de saída: os de antes.
- **Quem lê artefatos depois da execução:** procurei `LOWERING_PROOF_OUT` e `native-lowering-proof` em `tools/` e `docs/`:
  só `proof.sh` e `proof_tests.sh` (mais citações em docs). O `proof_tests.sh` instala o `hash` roteirizado por um `CXX`
  substituto que recebe `-o <caminho>` e continua funcionando sem mudança nesse ponto. Nada lê `$LOWERING_PROOF_OUT/hash`
  depois da execução. Procurado antes de construir: `proof_tests.sh` ampliado, sem arquivo novo.
- **Testes:** `proof_tests.sh` passou de 20 para 29 casos (os 20 antigos sem mudança): referência válida em cada um dos
  quatro nomes antigos (`hash`, `modes.txt`, `digests.raw`, `digests.new`) dentro da pasta de trabalho, um alias por link
  simbólico (para `digests.raw`) e um por caminho normalizado (para `digests.new`), com produtor completo e digests
  diferentes: saída 1, `DIFFERENT`, referência igual byte a byte; e três casos em que a pasta de trabalho fica vazia depois de
  sucesso, de diferença e de erro.
- **Mutação:** com os artefatos de volta a nomes fixos em `$out` (`wd=$out` e o `rm -f` do `hash`, sem `mktemp` nem `trap`),
  **os 9 casos novos caem** por asserção (saída 2 nos casos de `hash` e `modes.txt`, saída 0 nos de `digests.raw` e
  `digests.new` e nos dois aliases, pasta com restos nos três de limpeza); os 20 antigos passam. Desfeita.
- **Não rodou:** build real do `hash.cpp`, o corpus de dumps e o `msvc-check` (só `sh`, nenhum C++ tocado). Lacunas locais: nenhuma.
  A condição "Pare se" (`mktemp -d`) não se aplicou: funciona no `sh` do harness (dash).

### S16.56 Relato do usuário sobre a imagem no build `d1930fc` (planejador, 2026-11-14)

Relato do usuário, sem captura nem log novo além das partidas `101435` e `101549`
(`docs/logs/2026-11-14-carga-d1930fc/`): no Ocarina "tá tudo certo, aparentemente", tirando o desempenho ruim e **a
sombra, que continua piscando**; no Fire Emblem "não notei nada de estranho".

- **O que isso decide (grau: relato, uma sessão de jogo):** a ordem das escritas de compute (S16.43 a S16.46, padrão
  `barrier`) **não resolveu a piscada**. Continua sem atribuição: nenhuma partida com `compute_write_order=legacy` nem com
  `native_table_pointers=direct` foi comparada pela imagem. Os candidatos seguintes são os da tabela de S16.43 (3, 2 e 6).
- **Adiado pelo usuário:** a sombra que pisca e a conferência de que todos os meshes aparecem ("deixamos pra depois").
- **Não medido:** o Fire Emblem contra a âncora `c95aa82` (o relato é de imagem, não de saldo); o custo das barreiras.


### S16.57 Parecer do delta de S16-B2 sobre `49b4dc1` (revisor, 2026-11-14)

**Veredito:** bloqueado. [B] aberto: S16-B2, mesmo requisito de preservar a referência; caso adicional tardio.
Faixa da caixa 28: `4c1a82d..a4a468e`, ponto `0057505`.

- **Reparo conferido (verificado):** `proof.sh` põe os quatro artefatos numa pasta exclusiva criada por `mktemp -d`,
  remove-a por `trap` e compara antes de publicar. Isso protege as referências nos nomes fixos antigos e nos aliases
  cobertos pelos 29 casos de S16.55. As contagens e a mutação dos nove casos novos batem com o diff; não repetidas.
- **[B] S16-B2, ainda incompleto (tardio neste caso):** `proof.sh:111`, `mv "$wd/digests.new" "$digests"`, aceita um
  **diretório** como segundo argumento. A guarda `-ef` compara o diretório com a referência, mas `mv` publica dentro
  dele como `digests.new`. Se a referência for `<saída>/digests.new`, ela é sobrescrita depois da comparação. O mesmo
  ocorre quando a saída é link simbólico para esse diretório. Uma saída inválida não pode destruir a referência.
  **Sonda nova, motivada por essa semântica de `mv`:** script real, compilador substituto reaproveitando a forma de
  `proof_tests.sh`, produtor completo com um programa/modo e digest diferente. Controle com saída em arquivo:
  saída 1/`DIFFERENT`, referência preservada. Saída em diretório: saída 1/`DIFFERENT`, referência **alterada**; link para
  diretório: igual. `grep`/`sha256sum` ainda reclamam “Is a directory”, após a alteração. Nenhum dado real foi tocado.
  **Fecha quando:** destino que é diretório (inclusive link para diretório) é recusado com erro explícito antes de
  publicar/tocar a referência, ou a publicação garante a identidade exata do arquivo validado. Acrescentar os dois
  casos com referência `digests.new` preservada byte a byte e mutação que derrube asserção; manter o controle de saída
  em arquivo. Não pede rever o lowering nem enumerar os temporários de novo.
- **Controle causal (verificado, só rascunho):** cópia temporária do script com guarda `-d` antes do trabalho devolve 2
  para os dois diretórios, preserva ambas as referências e mantém o controle de arquivo em 1/`DIFFERENT`. É uma forma
  suficiente, não uma exigência de implementação. Não foi commitada alteração de ferramenta.
- **Fora do diff:** nenhum achado novo no tradutor. A análise de carga 7.9.57/58 distingue observação de hipótese;
  cache quente chegando à cena não mede custo do driver frio nem custo em execução. O usuário dispensou a rodada do
  Ocarina neste marco (`windows-pending.md`), sem demonstrar que a piscada foi corrigida.

**Rodou:** três cenários novos do wrapper e os três controles causais acima (6 execuções; sem traduzir shaders).
**Não rodou:** 29 casos e mutação já relatados, build real de `hash.cpp`, corpus, MSVC, GPU ou jogo. Os artefatos da sonda
ficaram em `/workspace/work/review-proof-directory/`; resultados e receita estão descritos neste parecer.

### S16.58 S16-B2, terceiro fechamento: destino que é diretório é recusado (planejador, 2026-11-14; sobre `fc573c7`)

**Decisão:** S16-B2 incorporado como S16.57 propõe, sem contestação (verificado em `proof.sh`: o `mv` final aceita um
diretório e publica dentro dele com o nome do temporário; a guarda `-ef` compara o diretório, não o arquivo publicado).
Forma escolhida, a do controle causal do revisor: logo depois da checagem de argumentos e **antes de qualquer build,
`mkdir` ou escrita**, `proof.sh` recusa com saída 2 e mensagem explícita um `<digest file>` que é diretório (`[ -d ]`,
que segue link simbólico, cobre os dois casos). Motivo de não usar `mv -T`: é GNU, e a ferramenta roda também fora do
Linux do CI; a recusa cedo também não gasta a execução.

- **Testes (em `proof_tests.sh`, ampliando, não arquivo novo):** saída em diretório e saída em link simbólico para
  diretório, os dois com a referência em `<saída>/digests.new`: saída 2, referência igual byte a byte, nenhum arquivo
  novo no diretório e nenhuma pasta `run.*` deixada. O controle de saída em arquivo com referência separada continua
  (1/`DIFFERENT`, referência intacta). **Mutação:** tirar a guarda tem de derrubar os dois casos por asserção.
- **Não fazer:** rever o lowering, os temporários (S16.54) ou os casos antigos; nada além da guarda, dos dois casos e
  do comentário do cabeçalho.
- **Verificação:** `proof_tests.sh` inteiro (29 + 2) e a mutação; `msvc-check` não se aplica (só shell).

### S16.59 Relato: `proof.sh` recusa destino que é diretório (codador, 2026-11-14; `bc1f6fe..0294abc`)

`0294abc`. Guarda `[ -d "$digests" ]` logo depois da checagem de argumentos, antes do `-ef`, do build e do `mkdir`:
saída 2 e mensagem que diz que o destino é um diretório; cobre o link simbólico para diretório. Comentário do cabeçalho
atualizado; nada além disso mudou (lowering, temporários e casos antigos intactos).

- **Testes:** `proof_tests.sh` 31 casos (29 + 2: diretório e link para diretório, os dois com a referência em
  `<saída>/digests.new`): exit 2, referência igual byte a byte, o diretório só com `digests.new`, nenhuma pasta `run.*`
  deixada, sem veredito no stdout. **Mutação:** guarda trocada por `if false` derruba os dois casos por asserção (exit 1
  e referência sobrescrita); controle sem mutação passa.
- **Não rodou:** `msvc-check` (só shell, como S16.58 diz); nenhuma execução de `proof.sh` com o `hash.cpp` real.
- **Só o Windows confirma:** nada.

### S16.60 Parecer do delta de S16-B2 sobre `118d577` (revisor, 2026-11-14)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. S16-B2 fechado. Caixa 32, `bc1f6fe..6943464`, ponto `0294abc`.

- **Reparo (verificado):** `proof.sh` recusa `[ -d "$digests" ]` com diagnóstico e saída 2 antes de construir,
  criar pasta ou publicar. O teste segue links simbólicos para diretórios e cobre exatamente os dois destinos da
  sonda S16.57. As guardas anteriores de identidade, a pasta exclusiva e a comparação anterior à publicação permanecem.
- **Testes e relato (verificado por leitura):** os dois casos novos conferem saída 2, referência byte a byte, ausência
  de arquivo novo, de restos e de veredito. Controle de saída em arquivo permanece. Os 31 casos e a mutação que
  derruba os dois novos estão documentados em S16.59 e no registro; o diff é coerente com essas contagens.
- **Fora do diff:** nenhum achado novo. Este aceite da ferramenta não substitui a validação de produto dos pareceres
  anteriores nem declara a piscada corrigida.

**Rodou:** só leitura do delta e dos relatos, `git diff --check` limpo. **Não rodou:** 31 casos e mutação já executados
pelo codador e pelo planejador; sem suspeita nova, não repetidos. Sem build real do hash, corpus, MSVC, GPU ou jogo.
