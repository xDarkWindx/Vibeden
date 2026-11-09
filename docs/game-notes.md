# Notas de outros jogos (fora dos três de referência e do Ocarina)

Registro de tentativas com jogos novos: o que rodou, onde parou e a primeira pista. Cada entrada é evidência para um item futuro,
não um pedido. Regras de sempre: nada ligado pelo ID do jogo; a descoberta vira regra geral no contrato responsável.

## Estado por item

Estado atual; as seções guardam o que valia na data de cada uma. O que falta rodar no Windows está em `handoff-planner.md` 3.

| Item | O quê | Estado | Seções |
| --- | --- | --- | --- |
| G1 | Mario Tennis Fever | passou da queda do áudio (rodada 4, com o G1.1); para aos ~41 s no `Configure` do decodificador de vídeo: depende do V1 | G1, G1.1 a G1.3 |
| G1.1 | `CircularBufferSinkInfo::CleanUp` sem ler `DeviceState` | aprovado (G1.3); falta `tests.exe "[audio-sink]"` e o áudio do FE e do Bananza | G1.1 a G1.3 |
| G2 | Kirby Air Riders | mesmo pânico do V1 aos 41 s; dois programas nativos recusados (S12 de `native-shader-gaps.md`); `nvmap UnpinHandle: Pin count imbalance` da rodada 1 **não analisado** | G2 |
| G3 | StarFox | laço em `LDSMAX` não decodificado: depende do C1 | G3 |
| V1 | `Configure` (101) aceita os nomes reais e loga toda recusa | aprovado (V1.2, delta V1-B1 em V1.4; correção de build MSVC `2a836bf` em V1.3); falta o jogo | V1, V1.1 a V1.4 |
| C1 | `LDSMAX`/`LDSMIN`/`LDUMAX`/`LDUMIN` no Dynarmic A64 | aprovado (C1.4); falta MSVC, arm64 e o StarFox | C1, C1.1 a C1.4 |

## G1. Mario Tennis Fever (`0400D4201C6EA000`)

**Rodada 1 (usuário, 2026-11-09; build `b7453ec`, log `eden_log.txt`).** Verificado no log:
- Carregado de um contêiner NUP "standalone update" (`nup.cpp:128`: "booting the update program directly"); ExeFS com patches
  `LayeredExeFS`; NSOs `rtld`, `main`, `sdk`.
- Logo depois de `ldr:ro RegisterProcessHandle` (80,017 s), **36 acessos a memória não mapeada** em endereços quase nulos (leituras e
  escritas de 0x0 a 0x24, `WriteExclusive32` em 0xc e 0x20, `Write64` em `0x6d6f7208`) e um aviso do Dynarmic (`sparse_large_vector.cpp:62`,
  região não alocada). Às 80,035 s, `RegisterModuleInfo` (um NRR, 1 hash) e **nada mais** até o usuário parar a emulação (182,9 s).
  Nenhum quadro apresentado, nenhum shader, nenhum `Critical`.
- **Leitura (hipótese):** o jogo seguiu com um ponteiro nulo (algo que ele esperava receber veio vazio: resposta de serviço, objeto do
  `ro`, ou dado do contêiner de update sem a base) e travou esperando. Não há traço de SVC no log (o filtro `Kernel_SVC:Trace` é recusado
  como classe desconhecida, `logging.cpp:134`), então não se sabe a última chamada.
- **Para a próxima tentativa:** log com a classe certa de SVC (ou `Service:Debug`) para ver a última chamada antes dos nulos; conferir se
  o jogo base está instalado além do update; o Eglantine/Lichii como referência do que o `ro` e os serviços devolvem para jogos de Switch 2.
- Observação de configuração: o log mostra NAND, SDMC, Save e Load apontando para a pasta antiga `eden-fefw\user` (`settings.cpp:141-145`).

**Rodada 2 (usuário, 2026-11-09; mesma build, log com `Kernel.SVC` em Debug).** O nome certo da classe no filtro é `Kernel.SVC`
(com ponto; `logging.cpp:63`), não `Kernel_SVC`. Verificado no log:
- Desta vez **sem** os acessos quase nulos da rodada 1: o jogo foi mais longe (split da GPU iniciado, áudio aberto, threads criadas,
  ~675 linhas de SVC).
- As últimas chamadas (65,1–65,34 s) se repetem: `MapPhysicalMemory`, `SetGpuMemoryAttribute` (máscara/atributo 0x20) e um par de pedidos TIPC
  ao mesmo serviço (handle `0x1d81d2`, comandos 0x75 e 0xe3; o handle veio de uma resposta do gerenciador de serviços às 64,99 s).
  Depois disso o processo **fecha sem mensagem**: queda. A diferença entre as rodadas (nulos numa, não na outra) sugere dependência de
  tempo ou de ordem; hipótese.
- **Próximo:** o `.dmp` desta queda (o `LocalDumps` do Windows está ligado para `vibeden.exe`) e, se possível, o nome do serviço do
  handle `0x1d81d2` (a linha do `sm:` com `GetServiceHandle` logo antes de 64,99 s).

**Rodada 3 (usuário, 2026-11-09; mesma build, filtro `Kernel.SVC` já certo desde o início).** Verificado:
- O handle `0x1d81d2` vem do comando 0x26 numa sessão aberta pelo gerenciador de serviços às 20,43 s; os comandos 0xe3 são o
  `NormalMapGpuMemory4K` da **sessão de GPU do Switch 2** (`am/service/gpu_session.cpp:139-158`), e o 0x75 vem sempre antes, com o mesmo
  endereço (registro da memória). Ou seja: o jogo mapeia dezenas de regiões de memória da GPU, todas com resultado 0 (sucesso).
- Último registro em 24,37 s (`MapPhysicalMemory`), depois nada: mesma parada sem mensagem da rodada 2, mais cedo no relógio (20 s contra 65 s,
  só porque a carga foi mais rápida). Sem acessos nulos de novo.
- Falta o `.dmp` para saber se a queda é no driver (como no Ocarina) ou no núcleo.

**Dump da rodada 3 (`vibeden.exe.30248.dmp`, lido sem símbolos).** Verificado: `EXCEPTION_ACCESS_VIOLATION` **dentro do `vibeden.exe`**
(`+0x1775cf9`), leitura do endereço `0xb4000005c40` (fora de qualquer faixa válida; parece um ponteiro montado de dois valores de 32 bits,
hipótese). **Não é no driver da NVIDIA**: é outra queda, diferente da do Ocarina, e o S11 não deve resolvê-la. Endereços de retorno na pilha
incluem `+0x1763c26`, `+0x1775d28`, `+0x61d720`, `+0x27e7a28`, `+0x23b2ea5` e uma cadeia em `+0x36c2cf8…+0x3776a94`. Precisa da pilha
simbolizada (PDB de `symbols\Main` da build `b7453ec`).

**Causa da queda (pilha simbolizada pelo usuário no Visual Studio, 2026-11-09).** Verificado:
`AudioCore::Renderer::CircularBufferSinkInfo::CleanUp()` linha 23 ← `InfoUpdater::UpdateSinks` (`info_updater.cpp:483`) ←
`System::Update` ← `IAudioRenderer::RequestUpdateAuto`, na thread do serviço de áudio. Quando o jogo troca o tipo de um sink que era
buffer circular, `UpdateSinks` chama `CleanUp()` do sink antigo; `circular_buffer_sink_info.cpp:19-25` lê o estado como **`DeviceState`** e
usa `upsampler_info`, mas o estado desse sink é um `CircularBufferState` (as primeiras palavras são posições do buffer): o "ponteiro"
`0xb4000005c40` é lixo e a leitura cai. Só o sink de dispositivo tem upsampler (`device_sink_info.cpp:15-25`). O Eglantine `78743f3`
corrigiu o mesmo ponto (o `CleanUp` do buffer circular só zera parâmetros e tipo). Código herdado do yuzu; vale para qualquer jogo que
troque ou remova um sink de buffer circular.

### G1.1 Pedido: `CircularBufferSinkInfo::CleanUp` não lê `DeviceState` (planejador, 2026-11-09; classe localizada)

- Corrigir `circular_buffer_sink_info.cpp`: o `CleanUp` do buffer circular não libera upsampler (não tem) e não reinterpreta o estado como
  `DeviceState`; zera parâmetros e tipo. Conferir se o `CircularBufferState` precisa soltar algo próprio (`address_info`) ao limpar, lendo o
  `Update` e o ciclo de vida do `PoolMapper`; se precisar, fazer; se não, dizer por quê.
- Conferir de passagem o mesmo padrão nos outros `CleanUp`/`construct_at` de sinks (`info_updater.cpp:470-500`) e relatar; não mudar o que não
  tiver defeito demonstrado.
- Teste: sink circular com as primeiras palavras do estado diferentes de zero; trocar o tipo pelo caminho de `UpdateSinks` (ou chamar
  `CleanUp`) não acessa memória nem libera nada; mutação que volte a leitura de `DeviceState` derruba (sob ASan, se o caso só falhar assim).
- Fora: o resto do renderer de áudio. **Windows:** Mario Tennis Fever passa do ponto da queda; FE/Bananza com áudio normal.

### G1.2 Relato: `CircularBufferSinkInfo::CleanUp` (codador, 2026-11-09; `bc26ca3`, base `39f16bb`)

- **Mudança** (`circular_buffer_sink_info.cpp`): o `CleanUp` só zera `parameter` e põe `type = Invalid`; saiu a leitura como `DeviceState`.
- **`address_info` não precisa ser solto** (verificado): `AddressInfo` guarda um `MemoryPoolInfo*` sem contagem de referência
  (`address_info.h:121-126,134-139`); `TryAttachBuffer`/`FillDspAddr` só preenchem o ponteiro (`pool_mapper.cpp:49-106`) e `PoolMapper::Unmap(cpu,size)`
  é um no-op (`:148-152`). O `construct_at` que segue o `CleanUp` em `UpdateSinks` refaz o objeto inteiro (`state.fill(0)`, `Setup(0,0)`).
- **Outros `CleanUp`/`construct_at` (`info_updater.cpp:470-500`): sem defeito demonstrado, nada mudado.** `DeviceSinkInfo::CleanUp` lê o
  `DeviceState` do próprio tipo e libera o upsampler (`device_sink_info.cpp:15-25`); `SinkInfoBase::CleanUp` só troca o tipo
  (`sink_info_base.cpp:10-12`); as três classes cabem em `sizeof(SinkInfoBase)` (`static_assert`) e o `construct_at` sem destrutor é inofensivo
  porque nenhuma tem membro com destrutor não trivial.
- **Observação, não alterada:** em `UpdateSinks` os spans `in_params`/`out_params` são criados com `memory_pool_count` e não com `sink_count`
  (`info_updater.cpp:466-469`); só é problema se o jogo mandar mais sinks que pools (o span é indexado por `i < sink_count`, sem checagem).
  Sem evidência de ocorrência; fica para o planejador decidir.
- **Teste:** `src/tests/core/audio_sink_cleanup.cpp` (`[audio-sink]`, 5 casos/62 asserções): estado circular sujo com um "ponteiro de upsampler" vivo
  na primeira palavra (nada é liberado, parâmetros zerados), o valor da pilha do dump (`0xb4000005c40`-like), controle do sink de dispositivo (ainda
  libera), sequência de `UpdateSinks` circular→dispositivo→circular→inválido, base inerte. Registrado em `src/tests/CMakeLists.txt`.
  `tools/audio-sink-harness/run.sh` compila o teste com os fontes reais dos sinks e do `UpsamplerManager`, `-O2` e ASan+UBSan, ordem declarada e
  aleatória (sementes 11, 12): 6 rodadas, 62 asserções cada, saída 0.
- **Mutação:** `mutants.sh` restaura o `CleanUp` antigo: controle sem mutação passa; o mutante derruba 2/2 casos (um por asserção
  `decoy->enabled` em `-O2`, outro por SIGSEGV), sem precisar de ASan.
- **Não rodou:** `circular_buffer_sink_info.cpp` e o `tests.exe` no MSVC/Windows; `pool_mapper.cpp`/`info_updater.cpp` não compilam na nuvem (fmt 9) e
  `UpdateSinks` não é chamado de fato (a sequência é reproduzida no teste); sem jogo. **Windows:** Mario Tennis Fever passa do ponto da queda;
  FE/Bananza com áudio normal; `tests.exe "[audio-sink]"`.

**Rodada 4 (usuário, 2026-11-09; build `4e593c8`, com o G1.1).** Verificado no log `20261109-085154_Main_base_4e593c8`: o jogo **passa da
queda de áudio**, roda a **60 FPS** com 2.158 draws/s, nenhum shader recusado. Aos 25,7 s, ao abrir um vídeo: `Native AV1 opened`, e
logo `INativeVideoDecoder command 101 (TIPC) replied 2001-0033` (`hle_ipc.cpp:606`), o jogo grava `SetTerminateResult 0x4201` e chama
`svcBreak` (pânico). Causa e pedido em **V1** abaixo (o mesmo do G2).

### G1.3 Parecer do diff G1.1 sobre `4b927a0` (revisor, 2026-11-09)

**bc26ca3 aprovado por leitura, sem [B].** O estado circular contém posições e AddressInfo, não
DeviceState/upsampler. CleanUp deixa de interpretar posições como ponteiro, preservando parâmetros
zerados e tipo Invalid. DeviceSinkInfo continua liberando seu próprio upsampler. PoolMapper::TryAttachBuffer
configura uma vista do pool, sem aquisição com contagem a desfazer; os mapeamentos pertencem ao pool.
A reconstrução do sink refaz estado/AddressInfo. Não foi identificada liberação removida indevidamente.
Casos cobrem cleanup repetido, posições não zero, troca de tipos e preservação/liberação do upsampler
pelo dono correto. O stub PoolMapper do harness não valida Update nem o mapper real; esse limite é
explícito. ASan/UBSan/mutação e a rodada Windows de G1.2 são relatos, não reexecuções desta revisão;
sem repetir testes redundantes. Nenhuma compilação de pool_mapper.cpp nem jogo nesta revisão.
O aceite é do defeito de cleanup, não dos outros problemas de G1/vídeo.

## G2. Kirby Air Riders (`040077201BE50000`)

**Rodadas 1–2 (usuário, 2026-11-09; `4e593c8`).** Verificado:
- Rodada 2: 60 FPS, mas **~300 draws/s recusados por falta de pipeline** contra 180 gravados; dois programas nativos recusados:
  `native indexed constant load mode` em `[00067b82 00000200 00008a00 000e7000]` e `unsupported native opcode` (`0x80d`) em
  `[0000780d c4321111 03fe0000 000fe200]` (dumps `…11cc243400_rejected_at_40` e `…11cc5fc300_rejected_at_410` no `dump_jogos.zip`). Pedido S12.
- Mesmo pânico do G1 aos 41,4 s: `INativeVideoDecoder command 101` responde `2001-0033`, `SetTerminateResult 0x4201`, `svcBreak`. Pedido V1.
- Rodada 1 terminou com `nvmap UnpinHandle: Pin count imbalance` (0,1 FPS); não analisado.

## G3. StarFox (`0400E88025B1A000`)

**Rodada 1 (usuário, 2026-11-09; `4e593c8`).** Verificado: 28 mil linhas `ExceptionRaised(exception = 0, …)` do Dynarmic (`0` é
`UnallocatedEncoding`, `interface/A64/config.h:31-33`) em duas PCs, palavras `F8284128` e `F8294149`. Decodificado: **`LDSMAX X8, X8, [X9]`**
e `LDSMAX X9, X9, [X10]` (atômico LSE de máximo com sinal, 64 bits). O decodificador do Dynarmic tem `LDADD`, `LDCLR`, `LDEOR`, `LDSET` e
`SWP` (`frontend/A64/decoder/a64.inc:40-54`), mas **não** `LDSMAX`/`LDSMIN`/`LDUMAX`/`LDUMIN`, embora estejam declarados em
`translate/impl/impl.h:302-322`. O jogo repete a instrução para sempre. Pedido C1.

## V1. Pedido: `Configure` (101) do decodificador de vídeo aceita os nomes reais (planejador, 2026-11-09; classe localizada)

**Evidência:** G1 rodada 4 e G2: o `Configure` devolve `ResultNotImplemented` e o jogo entra em pânico. Verificado no código
(`native_video_decoder.cpp:1034-1104`): o nome do codec só é aceito se o buffer tiver **exatamente** `"video/av1\0"` ou `"video/vp9\0"`
(`mime_is`, comparação de tamanho exato); um buffer maior com preenchimento, ou outro nome, cai em `ResultNotImplemented` **sem log**
quando a inicialização não foi adiada (só o ramo adiado loga, `:1072-1077`; AGENTS 5.1). O Eglantine `78743f3` lê o nome até o primeiro
zero (`strnlen`) e aceita `video/av01`, `video/av1`, `video/vp9`, `video/vp8`, `video/avc` (H.264) e procura `video/hevc`
(`nx2_gsv.h:2620-2650`, `nx2_video_decoder.cpp:32-46`). Não sabemos ainda qual nome estes jogos mandam.
- Ler o nome até o primeiro zero; aceitar os sinônimos de AV1 (`av01`); manter o que já funciona (Ocarina, Bananza).
- **Toda recusa do `Configure` loga em `Warning` o nome recebido** (em texto e os primeiros bytes), o tamanho do buffer e o codec da
  inicialização, para a próxima rodada dizer o que falta.
- Codec que não temos (por exemplo HEVC, se aparecer): recusa explícita com log, não sucesso falso.
- Teste do que for puro (leitura do nome: com e sem preenchimento, sinônimos, nome desconhecido); mutação que volte a exigir tamanho exato
  derruba. **Windows:** Mario Tennis e Kirby passam do vídeo, ou o log diz o nome recusado.

### V1.1 Relato: `Configure` do decodificador lê o nome do codec (codador, 2026-11-09; `462d058`, base `aa62109`)

- **Mudança** (`native_video_decoder.cpp`, `Configure`): o nome vem de `ParseVideoCodecName` (novo, puro, `native_video_codec_name.h`): lê **até o primeiro zero**
  (preenchimento e outros tamanhos de buffer não importam; sem zero, vale o buffer inteiro e o log diz "no terminator"), aceita `video/av01` como
  sinônimo de `video/av1`; `video/vp8`, `video/avc` e `video/hevc` são **reconhecidos só para serem nomeados** e continuam recusados (não os decodificamos;
  o H.264 do `Configure` usa o buffer como extradata, não como nome, e esse ramo não mudou). O que já funcionava (`video/av1\0`, `video/vp9\0`, Ocarina e Bananza)
  segue igual; o decodificador AV1, o EOS e o VIC não foram tocados.
- **Toda recusa loga em `Warning`** (`DescribeVideoCodecBuffer`): o nome como texto (bytes não imprimíveis viram `.`), os 16 primeiros bytes em hex, o tamanho do
  buffer e, no ramo adiado, o codec/formatos da inicialização; o ramo sem adiamento, que antes recusava em silêncio, agora também loga.
  Recusa por falha ao abrir o codec (nome aceito) usa a mesma linha ("or failed to open").
- **Teste:** `src/tests/core/native_video_codec_name.cpp` (`[native-video-name]`, 5 casos, registrado em `src/tests/CMakeLists.txt`);
  `sh tools/native-video-name-harness/run.sh` (`-O2` e ASan+UBSan, ordem declarada e sementes 11, 12): 6 rodadas, **5 casos / 39 asserções** cada, saída 0.
  Mutações (`mutants.py`, só por asserção): controle 0/5; **8/8 derrubadas**, inclusive `exact-size-required` (volta a exigir `name\0` exato, 4 de 5 casos) e
  `first-zero-ignored`.
- **msvc-check** (`run.sh aa62109`): `msvc-check: 3 file(s): 2 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)`.
  O `native_video_decoder.cpp` não compila nem passa pelo clang na nuvem (falta `libavcodec`): a edição dele foi só conferida por leitura.
- **Windows:** build; `tests.exe "[native-video-name]"`; Ocarina e Bananza com vídeo como antes; Mario Tennis e Kirby passam do vídeo **ou** o log traz
  `native video Configure refused: name "...", head=...` com o nome real, que é o que falta saber.

### V1.2 Parecer do diff V1 (revisor, 2026-11-09; `462d058`, base `aa62109`, sobre `1d04588`)

**Não aprovado: [V1-B1] aberto.** Peça nova, revisão por leitura do diff, do Configure e da
inicialização adjacente, do parser real, dos testes e das receitas. Os arquivos da peça não mudaram
depois de `462d058`. Sem execução de harness, mutações, sanitizer, msvc-check, build, MSVC, jogo ou
A/B nesta revisão; nenhuma sonda de memória no decodificador. Não houve motivo para repetir as
execuções já relatadas em V1.1 e na linha de `462d058` do validation-log.

**Aceitação do nome conferida.** `native_video_codec_name.h:28-45` busca o primeiro zero, compara
somente o nome completo e aceita av1/av01 e vp9, inclusive com preenchimento; prefixos, sufixos e
caixa diferente não viram codecs aceitos. Sem terminador, compara o buffer inteiro. VP8/AVC/HEVC
são classificados, mas não abrem novos decodificadores. `native_video_decoder.cpp:1042-1082` usa o
parser nos mesmos pontos onde usava mime_is; mantém a escolha adiada de VP9/AV1 e o ramo existente
de extradata H.264. O diff não altera EOS, VIC ou o trabalho de decodificação. O formatter limita
texto a 64 bytes, substitui controles e mostra os primeiros 16 bytes em hexadecimal (`:49-62` do
header). A mudança é localizada, sem seleção por jogo.

**[V1-B1] O log de recusa ainda não cumpre V1.** Evidência em
`src/core/hle/service/am/service/native_video_decoder.cpp`:
- `:1100-1104`: com AV1 inicializado diretamente e um nome recusado (por exemplo video/hevc),
  o Warning traz nome/head/tamanho, mas **não o codec da inicialização**, exigido expressamente
  pelo pedido também neste caminho. Só o ramo adiado em `:1074-1079` inclui esse campo.
- `:1082-1099`: nome aceito, mas input_capacity maior que a memória de transferência, deixa
  ResultInvalidSize e não passa por nenhum Warning. A falha de criação do evento em `:1094`
  também deixa ResultOutOfResource sem o diagnóstico pedido.
- `:1038-1041,1107-1112`: configuração repetida/estado inválido deixa ResultInvalidState só em
  Debug; pedido inválido deixa ResultInvalidCombination sem esse log final. Portanto a afirmação
  “Toda recusa loga em Warning” de V1.1 não corresponde ao fluxo completo.

**Critério de encerramento:** toda resposta de erro do Configure tem diagnóstico Warning que
identifica resultado/motivo e o contexto da inicialização; nas entradas com buffer de nome válido,
registrar nome/head/tamanho e codec da inicialização também sem adiamento. Quando pacote/buffer ou
inicialização não estão disponíveis, declarar isso explicitamente, sem forçar leituras de entrada
inválida. Preservar os resultados e os caminhos de sucesso existentes. Conferir por leitura todos
os ramos de saída de erro e cobrir o diagnóstico que for puro, com mutação que retire um campo ou
silencie um caminho derrubando a verificação. A forma da implementação fica com o codador.

**Testes/relato conferidos, sem reexecução.** Os cinco casos usam o header real e cobrem padding,
sinônimos, desconhecidos, ausência de terminador e texto de recusa. As oito receitas incluem a
volta à exigência de tamanho exato e ignorar o primeiro zero; o executor exige falha de asserção.
Contagens e resultados são os de V1.1, coerentes com a linha do validation-log. Esses casos cobrem
parser/formatter, não a seleção dos logs no Configure, por isso não encerram B1. O cpp do serviço
continua sem compilação na nuvem conforme o relato; MSVC e os gates de vídeo/jogos de V1.1 seguem
pendentes. Nenhum achado de memória ou fora do escopo foi acrescentado. `git diff --check` limpo.

### V1.3 Relato: delta do V1-B1, todo erro do `Configure` loga (codador, 2026-11-09; `bfcb7f4`, base `b4bdb68`)

- **Forma:** o `Configure` termina num **único ponto de saída de erro**: `if (!result.IsSuccess())` (antes de montar a resposta) chama `LOG_WARNING` com `FormatConfigureFailure`
  (puro, em `native_video_codec_name.h`): `result=0x…, reason: …; initialization: …; buffer: <nome, head, N bytes>` **ou** `buffer: not read (<por quê>)`. Cada ramo só
  atribui o motivo. Os dois avisos antigos (ramo adiado e ramo sem adiamento) saíram, para não haver duplicata. Resultados e caminhos de sucesso, aceitação do nome,
  decodificador, EOS e VIC: intocados.
- **Ramos de erro, um por um (conferidos por leitura):** pedido inválido → `ResultInvalidCombination`, motivo "request packet is not a valid configuration", buffer "not read" (o pacote foi
  recusado antes); estado → `ResultInvalidState`, "already configured" ou "not initialized", buffer "not read" (não se força a leitura); nome não decodificável →
  `ResultNotImplemented`, "codec name not supported by this decoder"; nome VP9/AV1 aceito mas o decodificador não abriu (ramo adiado) → mesmo resultado, "selected by name but the decoder failed to open";
  AV1 inicializado direto com nome recusado → "the name does not select the decoder this was initialized with" (**agora com a inicialização**, que faltava); `input_capacity` acima da
  transfer memory → `ResultInvalidSize` (**antes sem log**); evento de submissão não criado → `ResultOutOfResource` (**antes sem log**). A inicialização vem de `DescribeInitialization()`:
  adiada (codec/formatos), AV1 libgav1, AV1 FFmpeg, VP9, H.264 ou "none".
- **Teste:** `[native-video-name]` agora **9 casos / 59 asserções** por rodada (4 novos: campos, "not read" com motivo, hexadecimal completo do resultado, buffer vazio),
  `sh tools/native-video-name-harness/run.sh`: `-O2` e ASan+UBSan, ordem declarada e sementes 11, 12, saída 0. `configure_exit_check.py` (estrutural, roda no `run.sh`) exige uma
  chamada guardada antes da resposta, nenhum `return` no corpo e um único `LOG_WARNING`.
- **Mutações:** `mutants.py`: controle 0/9; **18/18 derrubadas por asserção** (as 8 do V1.1 e 10 novas: resultado, motivo, inicialização, buffer, tamanho, "not read" calado ou sem motivo, zero à
  esquerda e truncamento do hexadecimal, buffer vazio tratado como ausente). Do `configure_exit_check.py`: 4/4 (tirar a chamada, tirar a guarda, `return` antecipado, segundo `LOG_WARNING`).
- **Limite declarado:** a **seleção** do motivo em cada ramo do `Configure` (o `.cpp` não compila na nuvem) fica garantida por leitura e pela checagem estrutural, não por execução.
- **msvc-check** (`run.sh b4bdb68`): `msvc-check: 3 file(s): 2 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)`
  (`native_video_decoder.cpp`: falta `libavcodec`).
- **Windows:** build; `tests.exe "[native-video-name]"`; um `Configure` recusado deve produzir uma linha `native video Configure failed: …` com o nome real.

### V1.4 Parecer do delta V1-B1 (revisor, 2026-11-09)

**`bfcb7f4` aprovado; V1-B1 encerrado, sem [B] novo no delta.** Base `b4bdb68`, relato
`f5751a6`/V1.3; leitura sobre `acbbe0e`. Conferidos somente o bloqueante de V1.2 e o delta tocado.
Os arquivos da correção não mudaram depois do relato. O aceite do parser de V1.2 permanece.

**Evidência por leitura** em `src/core/hle/service/am/service/native_video_decoder.cpp`:
`Configure:1047-1137` conserva uma resposta final, sem retorno antecipado; qualquer Result de
erro alcança o único `LOG_WARNING` em `:1128-1132`. Pacote inválido e estado recusado indicam
explicitamente que o buffer não foi lido; ReadBuffer continua restrito ao mesmo ramo válido.
Nome recusado, falha de abrir o decoder adiado, capacidade excedida e evento não criado mantêm
seus resultados e recebem motivos correspondentes. `DescribeInitialization:237-245` inclui
codec/formatos adiados, AV1 libgav1/FFmpeg, VP9, H.264 ou ausência de inicialização, inclusive na
recusa de nome sem adiamento que motivou B1. O nome/head/tamanho vêm do buffer efetivamente lido;
span e string_views são usados enquanto seus dados locais estão vivos. Remover os dois avisos
anteriores evita duplicação. Não há alteração de aceitação do nome, abertura/seleção de codec,
configuração, resposta, EOS, VIC ou comportamento de sucesso.

**Testes e limites.** `FormatConfigureFailure`, no header real, é usado pela chamada de produção;
os quatro casos novos conferem campos, ausência de leitura com motivo, resultado hexadecimal e
buffer vazio presente. As mutações novas retiram esses campos ou os corrompem; continuam usando
o executor por asserção. Contagens/execuções de V1.3 conferem com a linha de `bfcb7f4` no
validation-log, sem reexecução nesta revisão. A checagem estrutural exige formato textual e ordem
das chamadas, não prova fluxo de controle C++ nem a seleção correta de motivos; esta última foi
conferida diretamente em cada ramo acima. Não atribuo ao script execução integrada do serviço.

Nenhuma suspeita exigiu repetir harness, mutações, sanitizers ou msvc-check. Não fiz sondas de
memória, build, MSVC, jogo ou A/B. `git diff --check` limpo. O cpp do serviço segue não compilado
na nuvem (libavcodec ausente no contexto do checker); o aceite não substitui o build Windows nem
uma linha real de recusa no log. Gates de vídeo/jogos de V1.1/V1.3 permanecem, com o prefixo atual
`native video Configure failed:`. As lacunas documentadas em V1.2 são encerradas por este delta.

**V1.3 correção (`2a836bf`, achada pelo build do usuário no MSVC):** `Configure` declarava `mime` como `std::vector<u8>` e atribuía o `std::span<const u8>` de `ReadBuffer()` (erro C2679,
`native_video_decoder.cpp:1062`). Agora é `std::span<const u8> mime`, como antes do V1-B1. Erro meu de tipo, não do desenho; a nuvem não compila esse arquivo (falta `libavcodec`), por isso o
relato V1.3 ("conferido por leitura") não o pegou. Conferido só um trecho equivalente com `g++ -fsyntax-only` (atribuição do span, `optional<span>` e o ternário) e o
`configure_exit_check.py`; a compilação real continua sendo a do Windows.

## C1. Pedido: `LDSMAX`/`LDSMIN`/`LDUMAX`/`LDUMIN` no Dynarmic (planejador, 2026-11-09; classe localizada com desenho curto; precisado em 2026-11-09 contra o código)

**Caminho comum** (o JIT de CPU roda todo jogo), por isso este desenho curto (AGENTS 2):
- **Problema verificado:** G3; as quatro famílias LSE (e as variantes `B`/`H`) não estão no decodificador A64.
- **Mecanismo (conferido no código, `src/dynarmic/src/dynarmic/frontend/A64/`):** as declarações já existem
  (`translate/impl/impl.h:302-322`); faltam as entradas no decodificador (`decoder/a64.inc`, junto de `LDADD`/`LDSET` em `:40-54`,
  mesmo padrão com o campo `opc` `100` SMAX, `101` SMIN, `110` UMAX, `111` UMIN, nas formas `B`, `H` e `1z` de 32/64 bits) e as
  definições em `translate/impl/load_store_exclusive.cpp`, pelo helper comum `AtomicRegisterOperationImpl` (`:55-97`): quatro valores novos
  em `AtomicRegisterOperation` (`:53`) e os casos no `switch` com `MaxSigned`/`MinSigned`/`MaxUnsigned`/`MinUnsigned` do emissor IR
  (`ir/ir_emitter.h:558-590`). O resto do helper fica igual: laço exclusivo com nova tentativa, ordem `ORDERED` quando `A` ou `R`, `Rt`
  recebe o valor lido estendido com zero, NZCV preservado.
- **Ponto que exige cuidado:** o helper estende com **zero** o operando e o valor lido (`:60`, `:63`). Para as formas com sinal de 8 e
  16 bits, a comparação precisa dos dois valores **estendidos com sinal** a 32 bits antes de `MaxSigned`/`MinSigned` (0x80 é negativo em
  8 bits); a escrita continua truncada à largura (`:82-86`) e `Rt` continua com o valor lido estendido com zero, como manda a arquitetura.
  Nas formas sem sinal e nas de 32/64 bits a extensão por zero existente basta.
- **O que não muda:** as instruções que já existem e o helper para elas; o monitor exclusivo.
- **Testes:** em `src/dynarmic/tests/A64/lse.cpp` (já tem `LDADD`/`LDSET` no mesmo molde, `:232`, `:316`), um caso por família cobrindo
  B/H/W/X; valores que separam com e sem sinal (0x80 contra 0x01 em B, 0x8000 em H, negativo contra positivo em W/X); `Rt = XZR`;
  `Rs = Rt`; endereço igual ao destino; memória vizinha preservada nas larguras pequenas; nova tentativa com escrita intermediária, como
  nos casos existentes. Mutações que devem derrubar: trocar com/sem sinal, trocar máximo/mínimo, estender com zero nas formas com sinal
  de 8/16 bits. Os testes do Dynarmic compilam com `DYNARMIC_TESTS` (`externals/CMakeLists.txt:12`); dizer se rodaram na nuvem.
- **Windows:** StarFox passa do ponto; FE e Bananza sem mudança.

### C1.1 Parecer do desenho C1 em `01cef3f` (revisor, 2026-11-09)

**Desenho aprovado, sem [B].** Revisão estática independente, sobre `aa33c67` do `dev`, que contém
`01cef3f`; o C1 não mudou depois dele. Só desenho: nenhuma implementação, execução ou mutação C1 entregue.
O planejador ainda fecha o desenho conforme AGENTS 2, tratando as deixas abaixo.

**Mecanismo verificado.** Em `src/dynarmic/src/dynarmic/frontend/A64/decoder/a64.inc:40-54`,
B/H fixam size=00/01 e `1z` seleciona W/X; os novos opc=100/101/110/111 mantêm o3=0 e não
colidem com SWP (o3=1). Há 12 entradas/definições novas, quatro famílias por três formas.
Não existe `a32.inc` nesta árvore: o decodificador A32 usa `arm.inc`, `thumb16.inc`, `thumb32.inc`,
`asimd.inc` e `vfp.inc`; os exclusivos A32 são outro caminho. LSE aqui é A64, sem mudança A32.
`load_store_exclusive.cpp:55-97` já captura endereço e fonte antes de escrever Rt, preserva NZCV,
trunca a escrita B/H, restaura o destino completo se a escrita falhar e volta à mesma PC para reler
memória. Serve também a Rs=Rt e Rn=Rt, inclusive com interferência; não exige outro monitor.
`ir/ir_emitter.h:558-587` oferece os quatro min/max escalares de 32/64 bits.

**Semântica arquitetural conferida.** Referência: pseudocódigo Arm A64 publicado em
[SMAX W/X](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmax.html),
[SMAX B](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmaxb.html),
[SMAX H](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmaxh.html),
[SMIN](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmin.html),
[UMAX](https://www.scs.stanford.edu/~zyedidia/arm64/ldumax.html) e
[UMIN](https://www.scs.stanford.edu/~zyedidia/arm64/ldumin.html), consultado nesta revisão.
O dado antigo retorna com zero-extension em B/H/W; a comparação com sinal é na largura do acesso,
portanto estender **ambos** os dados B/H com sinal a 32 bits implementa a mesma ordem, mantendo uma
vista separada com zero para Rt. W usa comparação signed32, X signed64. Rs/Rt=31 são ZR;
Rn=31 é SP (`a64_ir_emitter.h:208-255`, `load_store_exclusive.cpp:58-60,89`). Rt=ZR descarta só o
retorno, não a operação nem a escrita. Aquisição é `A && Rt != 31`, liberação é R. O `A || R`
existente usa ORDERED nos dois acessos: é conservador, inclusive com Rt=ZR, e não uma reprodução
exata desses dois atributos. Reutilizá-lo atende à ordem exigida; não reduzir ordenação nesta peça.
Em x64, `backend/x64/emit_x64_memory.cpp.inc:237-330` mantém monitor e barreiras no caminho ordered.
Os testes de resultado não provam ordenação concorrente; a revisão aceita a reutilização do mecanismo.

**[D1] Precisar a assinatura W/X no fechamento.** `translate/impl/impl.h:322-325` tem declarações,
mas falta `bool sz` nas quatro, ao contrário de LDADD/LDSET/SWP (`:318-326`). O padrão `1z` passa
esse argumento ao visitor. Ajustar declaração e definição para transportar a largura é necessário;
é complemento mecânico do mecanismo já escolhido, não mudança de contrato. A frase “declarações
já existem” não significa que estejam prontas para as novas entradas.

**[D2] Precisar onde estender e como verificar.** Os dados de `:60,63` já são U32 em B/H;
`SignExtendToWord(U32)` é identidade (`ir_emitter.h:437-445`). A vista signed deve partir do dado
U8/U16, ou recuperar explicitamente essa largura antes de estender. Não reutilizar a vista signed
na atribuição de Rt. Os testes pedidos conseguem distinguir sinal e máximo/mínimo: para memória
0x80 e fonte 1, os resultados B são SMAX=1, SMIN=0x80, UMAX=0x80, UMIN=1; Rt normal recebe 0x80.
H usa 0x8000, W/X o respectivo bit de sinal. Repetir com memória/fonte invertidas detecta extensão
errada isolada da fonte **e** da leitura; sem inverter, uma das extensões pode ficar sem testemunha.
Usar expectativas independentes do helper, dados altos sujos na fonte e no destino, e verificar
retorno completo com zero, bytes vizinhos, NZCV, PC e estado após a primeira falha e após sucesso.
Na interferência, escolher o dado novo para mudar o vencedor: só contar duas escritas não prova
recomparação. Rt=ZR deve verificar a memória e SP preservado, não apenas um retorno descartado.
As mutações de sinal, max/min e zero-extension B/H pedidas devem falhar por asserção com controle
verde; separar os defeitos de extensão de cada entrada e do retorno torna explícita a cobertura.
Tudo isso é critério para a execução futura, não resultado medido nesta rodada.

**[D3] Proteger o caminho compartilhado.** O molde existente de `tests/A64/lse.cpp:232-384` já
varia A/R e testa repetição/overlap, inclusive endereço=destino. Ampliar esse harness e rodar também
os casos LSE antigos (CAS, LDADD, LDCLR, LDEOR, LDSET, SWP), não apenas os quatro novos, como exige
AGENTS 2 para código compartilhado. Declarar A/R=00/01/10/11 e ZR na matriz. Não atribuir a esse
harness sequencial prova de aquisição/liberação. `externals/CMakeLists.txt:12` confirma DYNARMIC_TESTS.

**Arquitetura e limites.** Conforme `architecture-plan.md` 0, a descoberta vira consumidor do
helper JIT existente, localizado no decoder/visitor/helper, sem ID de jogo, política nova ou
estrutura espalhada. As operações antigas conservam seu caminho; a futura revisão do diff deve
conferir isso e os resultados/mutações. Windows e jogos continuam pendentes de implementação:
StarFox ultrapassar a instrução; FE/Bananza como controles. Nenhum build, harness, mutante,
sanitizer, MSVC, jogo ou A/B rodou nesta revisão documental; `git diff --check` é a verificação local.

### C1.2 Desenho fechado do C1 (planejador, 2026-11-09)

O codador lê o C1 e esta subseção; o parecer C1.1 é a referência das deixas. As três deixas entram, conferidas:
- **D1 (verificado, `translate/impl/impl.h:322-325`):** as quatro declarações W/X não têm `bool sz`, ao contrário de `LDSET` (`:321`).
  Acrescentar `sz` na declaração e na definição, como `LDADD`/`LDSET`; a frase "as declarações já existem" do C1 vale só para B/H.
- **D2:** a vista com sinal de B/H parte do dado de 8/16 bits (antes da extensão com zero de `:60`/`:63`, ou recuperando a largura), não
  de `SignExtendToWord` sobre o U32 já estendido, que é identidade. A vista com sinal só alimenta a comparação; `Rt` recebe o valor lido
  estendido com zero. Testes como em C1.1 D2: expectativas independentes do helper, memória e fonte também invertidas (para cada extensão
  errada ter testemunha própria), bits altos sujos na fonte e no destino, retorno completo, bytes vizinhos, NZCV, PC, estado depois da
  falha e do sucesso; na interferência, o dado novo muda o vencedor; `Rt = XZR` confere a memória e o SP preservado. Mutações separadas
  para a extensão da fonte, a da leitura e a do retorno, além de sinal e máximo/mínimo, cada uma derrubando por asserção com controle verde.
- **D3:** ampliar `tests/A64/lse.cpp` e rodar todos os casos LSE (CAS, LDADD, LDCLR, LDEOR, LDSET, SWP), não só os novos; matriz A/R
  00/01/10/11 e ZR declarada. Esse harness sequencial não prova aquisição/liberação; a ordem vem do `ORDERED` existente, sem mudança.

### C1.3 Relato: `LDSMAX`/`LDSMIN`/`LDUMAX`/`LDUMIN` no Dynarmic A64 (codador, 2026-11-09; `0ab4ef4`, base `1d04588`)

- **Mudança:** 12 entradas em `decoder/a64.inc` (opc `100` a `111`, formas B, H e `1z`), `bool sz` nas quatro declarações W/X de `impl.h` (D1) e os 12
  visitors em `load_store_exclusive.cpp`, sobre o `AtomicRegisterOperationImpl` (quatro valores novos). A vista com sinal de B/H parte do dado de 8/16 bits
  (`raw_observed`, `raw_operand`; D2); `Rt` e as formas sem sinal usam os valores estendidos com zero de antes; a escrita é truncada à largura. LDADD, LDCLR, LDEOR,
  LDSET, SWP, CAS, o monitor exclusivo e o ORDERED não foram tocados.
- **Os testes do Dynarmic RODARAM na nuvem.** Um CMake próprio (fora do repositório: `add_subdirectory` de `src/dynarmic` com `DYNARMIC_TESTS=OFF`, xbyak 7.22 clonado e instalado
  em `/tmp`, `fmt` 10 só de cabeçalhos, `common` reduzido a include, `--unresolved-symbols=ignore-all`) compila o JIT x64 real e `tests/A64/lse.cpp`. Todos os casos LSE (D3):
  **17 casos / 121327 asserções, passam** (os 16 antigos, 5167 asserções, passavam com a mudança). O harness é sequencial: não prova aquisição/liberação, que vem do ORDERED existente.
- **Caso novo** (`A64: LDSMAX/LDSMIN/LDUMAX/LDUMIN (B, H, W, X) against an independent reference`, 116160 asserções): família × largura × A/R (matriz completa) × Rs/Rt distinto,
  Rs=Rt, Rt=XZR × com e sem nova tentativa × dez pares (memória, fonte), cada par nas duas ordens e com o bit de sinal; referência escrita do texto da arquitetura, sem usar o tradutor;
  bits altos sujos na fonte e no destino, retorno completo (zero-extensão, sem sinal), SP preservado com XZR (e a fonte intacta), bytes vizinhos, NZCV, PC, estado depois da falha e do sucesso;
  na nova tentativa o dado intermediário é o primeiro candidato que muda o vencedor (quando nenhum muda, porque a fonte decide, a re-leitura ainda é conferida).
- **Mutações** (aplicadas ao fonte real, recompilando o JIT, restauradas e conferidas; controle depois: 17 casos verdes): **9 derrubadas por asserção**: SMAX sem sinal (480 asserções falham),
  UMAX com sinal (576), SMAX→MIN (816), UMIN→MAX (816), extensão da **fonte** com zero em SMAX (120) e em SMIN (144), extensão da **leitura** com zero em SMAX (192) e em SMIN (264),
  **retorno** estendido com sinal (1056). Uma décima, **decodificar LDUMAXB com o padrão de LDUMINB**, falha uma asserção e depois termina em SIGSEGV (rc 139): derrubada, mas não "limpa" pela regra de só asserção.
- **msvc-check** (`run.sh 1d04588`): `msvc-check: 4 file(s): 0 checked, 0 partial, 4 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)` (o Dynarmic fica fora do include path dele). A
  verificação de compilação é a do build do JIT acima (gcc, x86-64).
- **Não rodou:** MSVC/Windows, o backend arm64, o resto da suíte do Dynarmic (só `lse.cpp` foi ligado), jogo. **Windows:** StarFox passa da instrução; FE e Bananza sem mudança.

### C1.4 Parecer do diff C1 (revisor, 2026-11-09)

**`0ab4ef4` aprovado por leitura, sem [B]**, contra C1/C1.2 e as deixas de C1.1.
Base `1d04588`, entrega/encaminhamento até `b4bdb68`; árvore desta revisão `d214f3c`.
Os quatro arquivos Dynarmic da peça não mudaram depois da entrega. Aceite do diff; MSVC/Windows,
backend arm64 e gates de jogo continuam pendentes conforme C1.3. Não é marco validado no Windows.

**Mecanismo conferido.** Em `src/dynarmic/src/dynarmic/frontend/A64/`, as 12 entradas de
`decoder/a64.inc:52-63` têm opc 100/101/110/111, o3=0 e size B/H/1z; não substituem entradas
antigas nem invadem SWP. As quatro assinaturas W/X recebem sz e os 12 visitors encaminham a
largura/operação correta ao helper comum. `translate/impl/load_store_exclusive.cpp:60-65,85-106`
conserva os dados U8/U16 antes de estender; só SMAX/SMIN usam a vista com sinal, dos dois operandos.
W/X usam os min/max de 32/64 bits correspondentes. A escrita B/H é truncada e Rt recebe o dado
antigo com zero, sem confundir retorno e vencedor. Min/max do backend x64 usam condições signed e
unsigned correspondentes (`backend/x64/emit_x64_data_processing.cpp:1600-1695`).

Captura de endereço/fonte/destino, falha do store, restauração do destino completo, nova tentativa
na mesma PC, NZCV e ClearExclusive permanecem no mesmo helper. A seleção ORDERED continua A||R:
a ordenação conservadora de C1.1/C1.2 foi preservada, inclusive quando a arquitetura ignora acquire
com Rt=ZR. ZR descarta só o retorno; SP só é base quando Rn=31. Não há mudança de monitor nem
algoritmo paralelo ou regra por jogo.

**LSE antigas intactas, por comparação do diff.** Os casos Add/Set/Clear/Xor/Swap, os visitors
antigos, CAS e LDAPR não foram alterados. A extração de raw_operand/raw_observed dá às formas
antigas as mesmas expressões IR de ZeroExtend, ExclusiveMem e largura que tinham antes; os novos
casos signed não emitem extensões no caminho antigo. Os casos de teste antigos também não mudaram.
A regressão relatada roda o arquivo LSE inteiro. Rn=Rt não é dimensão da matriz nova (Rn é X0 e
Rt é X1/X2/ZR), mas o caso antigo `observed LDSETL retries with a destination that is also its
address` (`tests/A64/lse.cpp:355-384`) cobre o mesmo helper, com e sem escrita intermediária,
restauração do endereço na falha e retorno após sucesso. Aceito essa cobertura compartilhada para
esse requisito: os visitors min/max não têm caminho próprio de tratamento de endereço/destino.

**Testes de C1.2 conferidos por leitura.** O caso gerado cobre as quatro famílias, B/H/W/X, A/R
completo, fonte/destino distintos, Rs=Rt e Rt=ZR, pares invertidos e extremos, bits altos sujos,
retorno completo, memória vizinha dos dois lados, NZCV/SP/PC e estado após falha/sucesso. O oráculo
compara valores mascarados e sinal na largura, sem chamar o tradutor ou emissor. A escolha do dado
intermediário busca mudar o vencedor; quando a fonte já é o extremo, o retorno antigo ainda exige
releitura. As nove mutações normais de C1.3 distinguem sinal, max/min, extensão isolada da fonte,
da leitura e do retorno. Contagens conferem com a linha de `0ab4ef4` no validation-log e o relato;
não são execuções novas do revisor. O harness sequencial não prova ordenação concorrente.

**[D1] Veredito da décima mutação: não conta como kill por asserção.** O relato diz que trocar o
padrão de LDUMAXB pelo de LDUMINB termina em SIGSEGV/139, mesmo após uma asserção. A regra do
executor comum (`tools/common/catch2_executor.py`, controle `failed CHECK then signal`) recusa
exatamente essa combinação. Portanto o aceite usa **nove kills normais**, não dez; a décima é uma
execução com erro, honestamente distinguida em C1.3. Para creditar uma mutação de decoder, precisa
outra execução/caso que termine normalmente com falha de asserção e controle verde, sem depender
de sinal, erro de link ou UNREACHABLE do ambiente de teste. Isso não bloqueia esta entrega: C1.2
exige as mutações semânticas/da extensão, já atendidas pelas nove; não exige uma décima de decoder.
As entradas novas e sua seleção positiva são conferidas pelo diff e pelo JIT do controle relatado.

**[D2] Veredito de compilação: GCC real, sem cobertura MSVC.** `msvc-check` executado com quatro
not checked e zero checked não é uma aprovação de compilação, apesar de zero achados. C1.3 declara
o limite corretamente. O CMake externo compilou o JIT x64 real e o lse.cpp com GCC; o link com
`--unresolved-symbols=ignore-all` e common reduzido restringe a evidência aos caminhos executados,
não demonstra link do emulador nem funcionamento de rotas de erro. Não atribuí o SIGSEGV a uma causa
específica sem prova. Não há suspeita de sintaxe MSVC no diff que justifique repetir o GCC ou o
checker que não o alcança. O build Windows é gate pendente; o teste Dynarmic é dynarmic_tests com
DYNARMIC_TESTS, não se presume incluído em tests.exe do emulador. Um script/CMake reproduzível
versionado para esse recorte ajudaria a próxima execução; o CMake desta sessão ficou fora do git.

**Verificação e limites.** Li diff, fechamento, adjacente/helper/IR/backend x64, casos, callback de
exceção do testenv e regra de classificação, relato C1.3 e validation-log. Nenhuma nova execução:
sem harness, mutação, sanitizer, sonda, build, msvc-check, MSVC, arm64, jogo ou A/B. Não repeti as
rodadas do codador sem suspeita; o resultado com sinal foi excluído pela própria evidência relatada.
`git diff --check` limpo. Windows: compilar, executar a seleção LSE do alvo Dynarmic quando disponível,
StarFox ultrapassar as instruções observadas e FE/Bananza como controles. A mudança permanece
localizada no consumidor A64 do helper existente, conforme o desenho aprovado e architecture-plan 0.
