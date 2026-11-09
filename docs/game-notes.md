# Notas de outros jogos (fora dos três de referência e do Ocarina)

Registro de tentativas com jogos novos: o que rodou, onde parou e a primeira pista. Cada entrada é evidência para um item futuro,
não um pedido. Regras de sempre: nada ligado pelo ID do jogo; a descoberta vira regra geral no contrato responsável.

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
