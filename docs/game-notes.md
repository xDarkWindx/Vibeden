# Notas de outros jogos (fora dos três de referência e do Ocarina)

Registro de tentativas com jogos novos: o que rodou, onde parou e a primeira pista. Cada entrada é evidência para um item futuro,
não um pedido. Regras de sempre: nada ligado pelo ID do jogo; a descoberta vira regra geral no contrato responsável.

## Quadro

Estados: `handoff-template.md` 2. O que falta rodar no Windows: `handoff-planner.md` 3. O item de vídeo V1 (o `Configure` que
parava o Mario Tennis e o Kirby) está em `video-plan.md` 5, com os mesmos rótulos.

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| G1 | Mario Tennis Fever | `bloqueado` por G1-B2 (`SparseLargeVector`, regressão em `main` desde `cdce9b5d`); segundo delta (a corrida) no revisor (G1.8); vínculo com a trava no início segue hipótese | G1 (rodadas 5 e 6), G1.5–G1.8 |
| G1.1 | `CircularBufferSinkInfo::CleanUp` sem ler `DeviceState` | `aprovado`; falta `tests.exe "[audio-sink]"` e o áudio do FE e do Bananza | G1.1 (pedido), G1.2 (relato), G1.3 (parecer) |
| G2 | Kirby Air Riders | mesmo pânico do V1 aos 41 s; dois programas nativos recusados (`native-shader-gaps.md` S12); `nvmap UnpinHandle: Pin count imbalance` da rodada 1 sem análise de log; palpite de leitura em G2.1 | G2, G2.1 |
| G3 | StarFox | `aberto`; passou do `hwopus` 100 (G4); cutscene em vídeo com blocos velhos embaixo (rodada 2) | G3, G4 |
| G4 | `hwopus` 100, o codec de áudio do Switch 2 (StarFox e PRAGMATA) | `aprovado`; porte do Lichii `e30c43d`; faltam integração e jogos no Windows | G4, G4.1 |
| C1 | `LDSMAX`/`LDSMIN`/`LDUMAX`/`LDUMIN` no Dynarmic A64 | `aprovado`; falta MSVC, arm64 e o StarFox | C1.2 (desenho fechado), C1.3 (relato), C1.4 (parecer); C1 e C1.1 são o rascunho e a revisão dele |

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

**Rodada 5 (usuário, 2026-11-15; `668ad30`, log `20261115-103151`; comparada com `20261114-235538` em `e2787ab`).** Verificado:
os mesmos acessos quase nulos da rodada 1 logo depois de `ldr:ro RegisterProcessHandle` (leituras e escritas de 0x0 a 0x24,
`Write64` em `0x6d6f7208`, o aviso do `sparse_large_vector`), e nada mais até o usuário parar; idem no `e2787ab`. Em `6423987`
(`logs/INDEX.md`) o jogo rodou 43 s a 60 FPS. Nenhum commit entre `e2787ab` e `668ad30` toca CPU, kernel, loader ou serviços:
não é regressão desta faixa. **Hipótese:** corrida no início do processo (a rodada 2 já sugeria dependência de tempo). **Próximo:**
uma partida que trave e outra que passe, as duas com `Kernel.SVC:Debug`, para achar a primeira chamada que diverge.

**Rodada 6 (usuário, 2026-11-15; `2912197`, `eden_log.txt` com `Kernel.SVC:Debug`) e correção candidata (`cdce9b5d`).** Verificado no
traço: o jogo mapeia `0x1145007000`, cria 6 threads de trabalho (núcleos 0 a 5, argumentos em `0x1145007010…`), registra o `ro`
e, 2 ms depois do último `MapPhysicalMemory`, a thread do núcleo 0 trava um mutex num ponteiro nulo (`WriteExclusive32 @ 0xc =
0x881f2`, o handle dela); nenhuma SVC falha. O `MapPhysicalMemory` sobreposto (`0x1145024000` depois de `0x1145025000`) é
tratado certo (`KPageTableBase::MapPhysicalMemory`, lido). O aviso `FakePageFaultHandler … SparseLargeVector` aparece nas **três**
partidas que travam (`e2787ab`, `668ad30`, `2912197`) e em nenhum outro jogo, mas **6 ms depois** do primeiro acesso nulo nas três:
correlação, não prova. Defeitos verificados por leitura em `common/sparse_large_vector.{h,cpp}` (herdados do Eden `a3debcf`;
o Lichii `e30c43d` corrige os três): a região de um vetor liberado nunca sai da lista (compara página com byte); o limite inclui a
página depois do vetor; `ZeroRegion` descomita páginas da tabela de páginas que o JIT de outro núcleo pode estar lendo. Os três
levam o tratador a commitar uma página zerada onde não devia. **Rodou:** `tools/sparse-vector-harness` 3 casos (ASan+UBSan),
mutações 4/4, `msvc-check` 0. **Não rodou:** o ramo `_WIN32` (o tratador) não compila na nuvem, conferido só por leitura; a troca do
descomitar por zerar não é observável fora do Windows. **O que derruba:** o Mario Tennis travar do mesmo jeito com este build; aí a
próxima pista é a ordem de execução das threads de trabalho contra a principal.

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

### G1.4 Parecer do diff SparseLargeVector sobre `dbbc07c6` (revisor, 2026-11-15; `cdce9b5d`)

**Veredito:** aprovado. [B] abertos: nenhum.

- **[D] G1-D1:** a correlação do aviso com a trava do Mario Tennis não prova a causa; o aviso vem depois
  do primeiro acesso nulo. Alternativa: manter as partidas alternadas e a primeira SVC divergente como critério
  caso a trava persista; não encerrar o defeito do jogo por aprovação deste diff.
- **Fora do diff:** nenhum bloqueante novo encontrado. Leitura do tratador Windows não substitui execução dele.

**Rodou:** só leitura; conferidos os três casos ASan+UBSan, quatro mutações e MSVC sem achados relatados em G1
rodada 6. **Não rodou:** harness repetido; ramo `_WIN32` e jogo indisponíveis na nuvem.

### G1.5 Parecer da varredura de código sobre `ad8b5436` (revisor, 2026-11-18)

**Veredito** — bloqueado. [B] abertos em G1: G1-B2 (tardio).

- **[B] G1-B2** — uma leitura perto da borda de uma página reservada pode tirar a permissão de escrita da página
  vizinha já gravável. Evidência em `src/common/sparse_large_vector.cpp`, `FakePageFaultHandler` e
  `CommitVectorPage`: a sondagem da página seguinte chama `VirtualProtect(PAGE_READONLY)` mesmo quando a página
  já estava gravável. O bit de página gravável mantido por `SparseLargeVector` continua ligado. Em `cdce9b5d`,
  `ZeroRegion` passou a gravar zero também em páginas inteiras. Após a leitura simulada, limpar uma página inteira
  funciona no pai e dá SIGSEGV na árvore revisada. `Memory::MapPages` chama esse caminho ao limpar entradas da
  tabela de páginas, que o Dynarmic também lê diretamente.
- **Fora do diff** — `Set` já falhava no pai após a mesma perda de permissão. O vínculo com a trava do Mario Tennis
  segue em aberto.

**Fecha quando** a resolução da falta de leitura preserva a permissão de páginas graváveis e um teste dirigido
confirma que a escrita e a limpeza posterior funcionam. A sonda passou nas duas operações com uma cópia temporária
que evita rebaixar a proteção de uma página já comprometida.

**Rodou** — triagem automatizada dos 345 diffs `[EMULATOR CODE]` em `dev` (148 depois de `main`), leitura dirigida
dos caminhos de risco e seis execuções da sonda C++ (pai, atual e correção temporária × limpeza e escrita).
A sonda chamou o tratador compilado com `_WIN32` e usou `mprotect` para aplicar as permissões da API simulada.
Os 148 commits à frente passaram no `git diff --check` acumulado de `src/` com CRLF aceito.
**Não rodou** — Windows nativo, build completo ou jogo. PD2-E3-B1 permanece aberto em `draw-path-plan.md` 29.5.

### G1.6 Delta de G1-B2 (planejador, 2026-11-18; `a173bb20`)

- **Regra:** `SparseVectorRegion::StepFor` decide o passo de `CommitVectorPage`: página já comprometida com o acesso
  pedido fica como está; um pedido de leitura nunca toca página que já tem escrita. Reservada compromete; fora
  da reserva recusa, como antes.
- **Rodou:** sparse-vector 5 casos (ASan+UBSan), 6 de 6 mutantes mortos (dois novos: `read-downgrades`,
  `write-skips-upgrade`); msvc-check 0 achados, também com `--all-lines` nos dois arquivos.
- **Não rodou:** o tratador do Windows em si (só a decisão pura e a compilação MSVC); jogo. O vínculo com a trava do
  Mario Tennis continua hipótese.

### G1.7 Parecer do delta de G1-B2 sobre `a173bb20` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: G1-B2.

- **[B] G1-B2:** o tratador ainda pode rebaixar uma página gravável. Em `CommitVectorPage`, a leitura vê
  `MEM_RESERVE` em `VirtualQuery` e escolhe `Commit`. Entre a consulta e o `VirtualAlloc`, o caminho de
  escrita pode comprometer a página como `PAGE_READWRITE` e publicar o bit gravável em `CommitPage`.
  A leitura retoma com `VirtualAlloc(MEM_COMMIT, PAGE_READONLY)`, que pode trocar a proteção de uma página
  já comprometida. O teste de compatibilidade do Wine verifica essa troca ao repetir o commit com outra proteção.
  [VirtualAlloc](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-virtualalloc) ·
  [Teste do Wine](https://github.com/wine-mirror/wine/blob/17e0faedd9b42bee30b256f9967e820fbe1e3f3c/dlls/kernel32/tests/virtual.c#L2387-L2403)

  A sonda chamou o tratador real com `_WIN32`
  e intercalou `Set` após a captura da consulta da página vizinha. `Set` e `ZeroRegion` seguintes deram
  SIGSEGV com permissões aplicadas por `mprotect`. No controle, com a vizinha gravável antes da consulta,
  as duas operações passaram.
  **Fecha quando:** a resolução de falta de leitura preservar a escrita também quando disputada com o primeiro
  commit gravável, com teste dirigido que force essa ordem e confira a escrita e a limpeza.

**Rodou:** leitura do diff e dos chamadores; quatro execuções da sonda C++ com API de memória simulada
(duas operações no controle, duas intercaladas). **Não rodou:** Windows nativo e jogo na nuvem.
Os cinco casos, seis mutantes e msvc-check da entrega já estão registrados em G1.6.

### G1.8 Segundo delta de G1-B2: a corrida no commit (planejador, 2026-11-18; `ed78d276`)

- **Regra:** o tratador só compromete e só protege página do vetor como leitura e escrita, qualquer que seja o
  pedido (`SparseVectorRegion::CommitPageWith`). Nenhuma ordem entre a leitura e o primeiro commit gravável deixa o
  bit gravável ligado numa página só de leitura; sem trava no tratador. **Abre-se mão de:** escrita perdida pelo
  ponteiro cru numa página só lida deixa de dar falta.
- **Teste:** a decisão roda no harness com operações falsas e um gancho entre a consulta e o commit, que faz o que
  o escritor faz; a página continua gravável depois. Também o caso em sequência de G1.5, consulta que falha e
  commit ou proteção que falham.
- **Rodou:** sparse-vector 10 casos (ASan+UBSan), 7 de 7 mutantes mortos (novo: `read-commits-readonly`); msvc-check
  0 achados, também com `--all-lines`. **Não rodou:** o tratador real do Windows e a corrida real (só o modelo).

## G2. Kirby Air Riders (`040077201BE50000`)

**Rodadas 1–2 (usuário, 2026-11-09; `4e593c8`).** Verificado:
- Rodada 2: 60 FPS, mas **~300 draws/s recusados por falta de pipeline** contra 180 gravados; dois programas nativos recusados:
  `native indexed constant load mode` em `[00067b82 00000200 00008a00 000e7000]` e `unsupported native opcode` (`0x80d`) em
  `[0000780d c4321111 03fe0000 000fe200]` (dumps `…11cc243400_rejected_at_40` e `…11cc5fc300_rejected_at_410` no `dump_jogos.zip`). Pedido S12.
- Mesmo pânico do G1 aos 41,4 s: `INativeVideoDecoder command 101` responde `2001-0033`, `SetTerminateResult 0x4201`, `svcBreak`. Pedido V1.
- Rodada 1 terminou com `nvmap UnpinHandle: Pin count imbalance` (0,1 FPS); não analisado.

### G2.1 Palpite para o `Pin count imbalance` (planejador, 2026-11-09; leitura rápida do código sobre `d94477a`, **hipótese**, nada rodado)

- **Palpite:** desfixação dupla em `nvhost_as_gpu.cpp`: o mesmo handle pode ser solto pelo `mapping` no unmap e de novo pela
  limpeza de `native_sparse_pins`. Agravante em `NvMap::UnpinHandle` (`nvmap.cpp`): `pins` fica negativo, o `Pin` seguinte volta
  a zero em vez de um e o handle pode entrar na fila de desmapeamento ainda em uso, o que explicaria o 0,1 FPS.
- **Derruba:** o log com o id do handle mostrar que o desbalanceio vem de outro chamador (`graphic_buffer.cpp`,
  `native_video_decoder.cpp`, `graphics_supervisor.cpp`).
- **Rápido:** em `UnpinHandle`, não deixar passar de zero e logar o id do handle (hoje a linha não diz qual).
- **Elegante:** um guarda RAII de pin, com um dono por pin, de modo que soltar duas vezes não exista.

## G3. StarFox (`0400E88025B1A000`)

**Rodada 1 (usuário, 2026-11-09; `4e593c8`).** Verificado: 28 mil linhas `ExceptionRaised(exception = 0, …)` do Dynarmic (`0` é
`UnallocatedEncoding`, `interface/A64/config.h:31-33`) em duas PCs, palavras `F8284128` e `F8294149`. Decodificado: **`LDSMAX X8, X8, [X9]`**
e `LDSMAX X9, X9, [X10]` (atômico LSE de máximo com sinal, 64 bits). O decodificador do Dynarmic tem `LDADD`, `LDCLR`, `LDEOR`, `LDSET` e
`SWP` (`frontend/A64/decoder/a64.inc:40-54`), mas **não** `LDSMAX`/`LDSMIN`/`LDUMAX`/`LDUMIN`, embora estejam declarados em
`translate/impl/impl.h:302-322`. O jogo repete a instrução para sempre. Pedido C1.

**Rodada 2 (usuário, 2026-11-15; `dbbc07c`, captura).** A cutscene em vídeo roda a 30 FPS; na faixa de baixo do quadro do vídeo
aparecem blocos de quadros anteriores. Lido: a conversão YUV → RGBA em faixas (`native_video_decoder.cpp`, `convert_and_swizzle`)
cobre todas as linhas, então não é o resto da divisão entre threads (verificado por leitura). **Hipóteses:** a última fileira de blocos
do block-linear quando a altura não é múltipla de 128 (altura de bloco fixa em 16 GOBs), ou referência errada no decodificador.
**Próximo:** o log da partida (linhas `Native AV1 opened` e `Native video WxH`), para saber resolução, pool e altura.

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

## G4. `hwopus` 100: o codec de áudio do Switch 2 (StarFox e PRAGMATA; planejador de shaders, 2026-11-15)

**Problema (verificado nos logs `20261115-103151`, `668ad30`, e `20261114-235538`, `e2787ab`).** StarFox (`0400E88025B1A000`) e
PRAGMATA (`0400C76024710000`) chamam `hwopus` comando 100 logo depois de iniciar a GPU; o auto-stub responde sem objeto,
a primeira chamada à sessão filha acusa "object_id 6 is too big", o jogo grava `SetTerminateResult 2010-0212` e entra em pânico
(`svcBreak`). O PRAGMATA leva ~18 s em silêncio depois do `SocketImpl domain=28` antes de chegar lá: na partida de `668ad30` ele foi
parado aos 12 s, antes do pânico. O StarFox também chama `IVi2Session` 103 (respondido `2001-0033`, sem efeito visível depois).

**Porte (Lichii `e30c43d`, em bloco: serviço novo, isolado).** `hwopus` 100 (`GetClientSession`) devolve um `IClientSession`
(`GetInstanceSize`, `GetManagerSize`, `OpenManager`) e a sessão de gerenciador (`InitializeInstance`, `FinalizeInstance`,
`Execute`), que decodifica em lote com libopus num anel em memória compartilhada com o jogo (`hardware_audio_codec.cpp`,
`audio_core/opus/batch_decoder.cpp`); `Memory::Read32Acquire` lê os índices do anel. **Desvios declarados:** a parte sem kernel
(verificação do pedido, parâmetros, layout, estado do lote) foi para `hardware_audio_codec_protocol.cpp`, para rodar na nuvem;
os testes do Lichii foram para `src/tests/core/` em dois arquivos (os que precisam de `Core::System` ficam no `tests.exe`); não
entrou a mudança do Lichii no tamanho do buffer dos objetos de decodificação (tamanho fixo do libopus sem DRED), que é outro
efeito; o `IVi2Session` 103 do Lichii também não (não derruba o jogo).

**Rodou:** `tools/hwacod-harness` 18 casos (6 + 3 nossos de protocolo, 8 + 1 nosso do lote), 970 asserções, -O2 e ASan+UBSan;
mutações 10/10 (uma equivalente trocada: a taxa do `ParseParameters` é refeita no `RequiredBytes`); `msvc-check` 0 achados em 16
arquivos, inclusive o serviço, o teste com `Core::System` e o `memory.cpp`. **Não rodou:** os 3 casos de `Core::System` e o
jogo (Windows). **Classe:** localizada (serviço novo; `Read32Acquire` é leitura nova, não muda as existentes); diff ao revisor.

### G4.1 Parecer do diff hwopus 100 sobre `dbbc07c6` (revisor, 2026-11-15)

**Veredito:** aprovado. [B] abertos: nenhum. Inclui `c8629891`, `964dabf7` e a dependência Opus do
`msvc-check` (`3926f48c`).

- **[D] G4-D1:** as sondas puras não executam o ciclo de sessão, transferência de memória e publicação do anel
  com `Core::System`. Alternativa: executar os três casos pendentes no `tests.exe` e validar áudio e avanço
  dos dois jogos no Windows, conforme `windows-pending.md`; a aprovação não afirma que já chegam ao jogo.
- **Fora do diff:** nenhum bloqueante novo encontrado por leitura dos limites, lifetime e ordem de publicação.

**Rodou:** só leitura; conferidos 18 casos/970 asserções em O2 e ASan+UBSan, dez mutações e MSVC em 16 arquivos
no relato G4. **Não rodou:** testes repetidos; integração `Core::System` e jogos indisponíveis na nuvem.
