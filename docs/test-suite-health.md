# Saúde da suíte `tests.exe`

Estado da suíte completa (`tests.exe "~[.]"`) e o item T1. Um teste quebrado não protege; um caso que espera rejeição e
recebe aceite pode esconder tradução errada. Cada falha se resolve com evidência: ou a produção está errada (corrigir,
pela classe do efeito), ou o teste ficou velho depois de uma mudança deliberada (atualizar o teste citando a mudança).

## T1. Primeira execução completa (2026-11-08)

Build `9ca9341`, MSVC `Release`, Catch2 3.13.0; logs `20261108-002749_Main_tests_cffe556.txt` (parou no SIGSEGV) e
`20261108-003742_Main_tests_9ca9341.txt` (filtro `~[.] ~*UpdatePagesCachedBatch*`): **764 casos, 745 passam, 16 falham,
3 falham como esperado** (os `[!shouldfail]` de `list_diag.cpp:3002,3038,3043`, documentados; não mexer). A suíte
inteira não rodava desde a L4 (só filtros), então a origem de cada falha é desconhecida. O clone da nuvem é raso
(grafo em `3166661`): história anterior só com `git fetch --unshallow`.

| Grupo | Casos | Sintoma | Primeira leitura (planejador, hipótese) |
| --- | --- | --- | --- |
| G1 `memory_tracker.cpp` | `Small region` :82, `Rasterizer counting` :122, `Out of bound ranges 1/2/3` :324/:341/:354, `Sparse regions 2` :379, `Cached write downloads` :541, `FlushCachedWrites batching` :570; **SIGSEGV** em `DeviceMemoryManager: UpdatePagesCachedBatch basic` :576 | o rasterizador falso nunca recebe atualização (`Count() == 0` em todos) | mudança de quando/como o `WordManager` publica a contagem de páginas (`word_manager.h:297,310`, lote via `UpdatePagesCachedBatch`); o mock tem os dois métodos (`memory_tracker.cpp:31,47`). É contrato de memória: se for produção, o efeito é o cache de páginas do guest |
| G2 `native_shader.cpp` | `full warp synchronization` :2031 (3 gerações), `scalar attribute stores` :1658, `predicated loop exits` :3254 (2), `unsigned global maximum` :8937, `mip count queries` :9530 (2) | `REQUIRE_FALSE(LowerToMaxwell(...))`: entrada que o teste espera rejeitada é aceita | o tradutor foi ampliado por merges (`[merge-*]`) sem atualizar os casos de rejeição. Exemplo verificado: `:8934` espera rejeitar `RED` U32 MIN (`0x0090e100`), que o `[merge-red-ops]` aceita de propósito (`lower_to_maxwell.h`, caso `0x98e`). Cada caso precisa da mesma conferência: a entrada aceita é traduzida corretamente? |
| G3 QMD nativo | `native_semaphore.cpp:128` (flags 0, esperado 7); `native_gpu_characteristics.cpp:474` (recebe "native shader dispatch skipped", espera "required") | semântica do agendador de QMD e da string de erro | `native_qmd.h:63,123` e `kepler_compute.cpp:187,197` mudaram o caminho de dispatch pulado; ver se o teste ficou velho ou se a liberação de dependências mudou (risco de travar ou liberar cedo) |
| G4 `calibration_configuration_job.cpp:129` | status 0, esperado Completed | teste de UDP local | provável dependência do ambiente (rede/firewall do Windows); confirmar antes de tratar como defeito |

**Pedido (codador; classe localizada por grupo, contrato se a causa for produção em G1 ou G3):**
1. Para cada falha, achar a causa com `arquivo:linha` e classificar: produção errada, teste velho (citar a mudança que o
   envelheceu) ou ambiente. Começar por G1 (o SIGSEGV derruba a suíte) e G2 (risco de tradução errada silenciosa).
2. Teste velho: atualizar o teste para a semântica atual **e** provar que a entrada antes rejeitada agora é traduzida
   corretamente (execução no IR, como os casos vizinhos fazem), não só mudar o `REQUIRE_FALSE`. Se não der para provar,
   a produção volta a rejeitar.
3. Produção errada em G1/G3 (memória, dependências de QMD): parar e reportar; vira desenho de contrato.
4. G4: se for ambiente, marcar o caso com uma tag que o tire da suíte padrão do Windows só com motivo escrito; não apagar.
5. Rodar na nuvem o que compilar (G2 pelo harness nativo, G1 se o `memory_tracker.cpp` compilar só com cabeçalhos);
   declarar o que fica para o `tests.exe`.
6. Fim esperado: `tests.exe "~[.]"` sem falhas além dos 3 `[!shouldfail]`. Entregas por grupo, cada uma com sua linha
   no `validation-log.md`.

## T1.1 Resultado do codador (2026-11-08, base `71875a5`)

O clone foi desraso (`git fetch --unshallow origin dev`): a história inteira do repositório é o import `1098cea`
("Import Eden a3debcf") mais o trabalho do Vibeden. Os arquivos de teste e o código das falhas de G1 chegam todos em
`1098cea`: nenhum merge do Vibeden os envelheceu; são casos que **nunca passaram** contra o código que os acompanha.

### G1 `memory_tracker.cpp` (entrega G1)

Causa de cada falha, com evidência (reproduzido na nuvem: o harness novo compila os casos do `MemoryTracker` contra os
`memory_tracker_base.h`/`word_manager.h` reais; antes da correção: **30 casos, 22 passam, 8 falham**, as mesmas 8 do log):

| Falha | Causa | Evidência |
| --- | --- | --- |
| `Small region` :82, `Rasterizer counting` :122, `Out of bound ranges 1/2/3`, `Sparse regions 2`, `Cached write downloads` :541 | **teste velho** (o dublê) | `WordManager::ApplyCollectedRanges` publica toda mudança de contagem por `UpdatePagesCachedBatch` (`word_manager.h:297`); `NotifyRasterizer` (`:310`, `UpdatePagesCachedCount`) não é chamado por nenhum caminho dos casos. O dublê tinha o método de lote vazio (`// TODO: for now assume fine?`), então a contagem ficava em 0. Corrigido: o lote aplica cada faixa (como `DeviceMemoryManager::UpdatePagesCachedBatch`, `device_memory_manager.inc:681`) e conta uma chamada. Com isso 7 dos 8 passam sem tocar nos `REQUIRE` |
| `FlushCachedWrites batching` :570 | **teste velho**, premissa errada, não só o dublê | o caso esperava um lote único no `FlushCachedWrites` com `(c+PAGE, 3*PAGE)`. No código: `CachedCpuWrite` marca as páginas `Untracked` e publica o -1 na hora (`word_manager.h:129-153`, uma chamada por escrita; o caso vizinho `Cached write downloads` exige `Count()==63` **antes** do flush); o flush só coleta `~Untracked & cached` (`:262-268`) e não acha nada. Além disso as páginas 1, 2 e 4 nunca formariam 3 páginas contíguas (a 3 não foi escrita). Reescrito para o comportamento real (uma chamada por escrita, o flush não publica nada, contagem 125) e acrescentado um caso de lote com várias faixas |
| **SIGSEGV** `DeviceMemoryManager: UpdatePagesCachedBatch basic` :576 | **teste inválido (uso indevido do gerenciador); hipótese por leitura, não reproduzida** | `UpdatePagesCachedCountNoLock` indexa `registered_processes[asid.id]` (`device_memory_manager.inc:576`), um `std::deque` (`device_memory_manager.h:210`) que fica **vazio** até `RegisterProcess` (`.inc:546-554`); o caso nunca registra processo, então o índice 0 de um deque vazio é comportamento indefinido. A produção registra o processo antes de rastrear páginas. O caso passa a chamar `RegisterProcess(nullptr)` (um processo nulo é aceito: o código testa `!= nullptr` antes de usar, `.inc:579,587`; as páginas sem backing caem em `vpage == 0`, `.inc:599`). **Não rodei**: o gerenciador pede a biblioteca `core` inteira (MSVC); o `tests.exe` decide. |

**Observação fora do pedido (não mudei produção):** `DeviceMemoryManager::UpdatePagesCachedBatch` funde faixas
**sobrepostas** (`device_memory_manager.inc:665-669`); contagens são aditivas, então uma sobreposição seria contada uma
vez. O único chamador (`ApplyCollectedRanges`) passa faixas disjuntas por construção, então não há efeito hoje.
Também não há guarda para `registered_processes` vazio no caminho de produção. Ficam como risco registrado, sem
defeito observado.

Cloud: `sh tools/memory-tracker-harness/run.sh` → **31 casos / 211 asserções** em `-O2` e em ASan+UBSan (os 29 casos
do `MemoryTracker` originais + 2 do lote; o caso do `DeviceMemoryManager` fica para o `tests.exe`).
`sh tools/memory-tracker-harness/mutants.sh` (executor comum): controles 10/10; controle 0/31; `no-coalesce` 1/31
(`FlushCachedWrites batching`, que depende da fusão entre palavras), `drop-batch` 9/31 (os 8 casos que falhavam mais o
novo). Uma mutação de sinal trocado não entra: faz o dublê lançar "negative page" dentro de função `noexcept`
(`std::terminate`), que o executor recusa como não sendo falha de asserção.
Fica para o `tests.exe`: o caso `DeviceMemoryManager` (o SIGSEGV) e a suíte completa.

### G2 `native_shader.cpp` (entrega G2; produção não mudou)

Reproduzido na nuvem com o IR e o frontend Maxwell **reais**: `sh tools/native-shader-harness/ir_suite.sh` compila o
`native_shader.cpp` inteiro contra os objetos do `shader_recompiler` (fmt 10 e SPIRV-Headers baixados; o link ignora
símbolos do backend SPIR-V, de `Settings` e do logger, então um caso que os alcançasse cairia com SIGSEGV, não
passaria). Antes: as 9 falhas do log (`full warp` 3 gerações, `scalar attribute` 1, `predicated loop exits` 2,
`unsigned global maximum` 1, `mip count` 2) reproduzidas com a mesma linha. **Causa de todas: teste velho**, não
tradução errada: cada `REQUIRE_FALSE` apontava para uma entrada que um merge `[merge-*]` do `0b1ba0d` (2026-10-31, "NS2
support and Fire Emblem: Fortune's Weave fixes") passou a aceitar de propósito (a história do repositório é esse commit
e o import; o clone foi desraso). Nenhum `REQUIRE_FALSE` foi só afrouxado: cada um virou uma prova no IR/CFG da entrada
agora aceita, mais uma rejeição que continua valendo.

| Caso | Entrada que o teste esperava rejeitada | Por que é aceita | Prova que a tradução é correta (execução na nuvem) |
| --- | --- | --- | --- |
| `scalar attribute stores` :1658 | `AST` com bit 74 (2 componentes) de `RZ` | `[merge-ast-rz]` (`lower_to_maxwell.h:2700`): um `AST` vetorial de `RZ` vira lojas escalares (o Maxwell incrementaria o registrador-fonte e daria a volta no RZ) | 2 e 4 componentes: exatamente 2 e 4 `AST` traduzidos e, no IR, 2 e 4 `SetAttribute` consecutivos de `PositionX` em diante, cada um lendo `RZ` (`GetRegister R255`, nunca um vizinho). Continua rejeitado: bit 76 (acesso indexado) |
| `full warp synchronization` :2031 (3) | `BSSY` com alvo movido para depois do `WARPSYNC` | `[merge-warpsync-bare]` (`:3576-3600`): um `WARPSYNC` de máscara cheia que nenhum desvio alcança não tem o que juntar; vira `NOP` | lowering = `SSY, SYNC, NOP, EXIT` (o `SYNC` pula o `WARPSYNC`); o `NOP` não gera instrução de IR (nenhuma barreira). Continua rejeitado: `WARPSYNC` alcançado por um `BRA` |
| `unsigned global maximum` :8937 | `RED` U32 **MIN** (`0x0090e100`) | `[merge-red-ops]` (bits 87–89 escolhem ADD/MIN/MAX/INC/DEC/AND/OR/XOR) | caso novo `unsigned global minimum`: `GlobalAtomicUMin32` no IR, 25 pares (atual × operando) conferem `min`, ponteiro de 64 bits e todos os registradores/predicados preservados (a máquina de teste ganhou `GlobalAtomicUMin32`). Rejeições restantes do caso (`0x07..`, bit 0) mantidas |
| `mip count queries` :9530 (2) | `TXQ` com segundo destino real (bits 64–71 = R0) e máscara de 1 componente | o segundo destino só carrega o 3º/4º componentes; com 1 componente o resultado vai para o primeiro destino via scratch R250 e uma cópia | IR: 1 `BoundImageQueryDimensions` sobre o mesmo registrador, `SetRegister R250 ← CompositeExtractU32x4[3]` e `SetRegister Rd ← GetRegister R250`, **nenhuma** escrita no segundo destino; `Rd ≥ 248` continua rejeitado; bits acima da máscara também |
| `predicated loop exits` :3254 (2) | (a) laço com retorno ao próprio `SSY` (`-0x40`); (b) `MOV` de registrador trocado pela forma imediata (`0x202→0x802`) | (a) é um `BRA` incondicional comum; o `Flow::CFG` indexa blocos por endereço e mantém a pilha da primeira visita (`control_flow.cpp:535-554`), então reentrar no `SSY` refaz o mesmo alvo, como o `BSSY` nativo reescreve seu registrador de barreira; (b) é outra instrução válida | (a) caso novo `predicated loop may re-enter...`: CFG finito (5 blocos), `SYNC` fecha o escopo uma vez, o abridor é visitado 1+n vezes para n = 0, 1, 3 voltas, a pilha na junção tem o `SSY` e a saída não; (b) `MOV32I R5` com o imediato da palavra 1 e uma escrita de R5 no IR; na geração aritmética continua rejeitado. Alvo antes do início do programa também continua rejeitado ("destination alignment") |

Nuvem: `ir_suite.sh` (casos `Native full warp*`, `scalar attribute*`, `predicated loop*`, `unsigned global*`, `mip count*`,
`Native global reduction*`): **12 casos / 729 asserções**, passam. Mutantes dos lowerings (`ir_mutants.sh`, executor
comum, 7 casos-alvo + 2 do RED, controle 0/9): `bare-warpsync-barrier` 1, `reached-warpsync-accepted` 1,
`ast-rz-one-component` 1, `ast-rz-same-address` 1, `red-op-dropped` 2, `txq-copy-wrong-scratch` 1,
`backward-branch-late` 1, todas por asserção. Tentativas que o executor **recusou** (e saíram da lista): deslocamento
de desvio errado (o `Flow` lê fora do código e cai com SIGSEGV) e "laço incondicional" (o laço-de-volta já é
incondicional por desenho; a guarda fica no `BREAK`, `e24000000088000f`). O `native-shader-harness/mutants.sh` (RED) e os
demais executores comuns foram repetidos depois de mudar `header_mutants.py` (staging 0/12 e 7, composite 0/6 e 5,
RED 0/3 e 6, tracker 0/31 e 2): sem regressão. Fica para o `tests.exe`: o arquivo completo e a suíte.

### G3 QMD nativo

| Falha | Causa | Evidência |
| --- | --- | --- |
| `native_gpu_characteristics.cpp:474` | **teste velho** (corrigido) | o arquivo ainda fixava `EDEN_NATIVE_STRICT=1` ("these tests cover the strict (stalling) behavior"); `38b464b` (2026-11-03, "remove the remaining diagnostics and experiment switches") apagou o modo `strict` de `native_qmd.h` mantendo o padrão ("default behavior kept"): um despacho que o backend não roda é pulado, o QMD **completa** e os releases acontecem (`native_qmd.h:97-100,122-127`; `kepler_compute.cpp:187-197`). Nada mais lê a variável. O caso passou a esperar `"native shader dispatch skipped"`, `order == {1, 2}` (despacho, release) e QMD `loaded|scheduled|completed`; o ramo de sucesso e o `RejectShaderDispatch` ("required") seguem cobertos. Passa na nuvem (`native_gpu_characteristics.cpp` compilado e rodado: o caso, 11 asserções) |
| `native_semaphore.cpp:128` | **PRODUÇÃO ou contrato: parado, vira desenho (AGENTS 4.3 / pedido, passo 3)** | `native_qmd.h:48-54` apaga os estados **completos** quando o mapa chega a 4096 entradas ("history, Eglantine 6e7edd7"). O caso (`Shared native QMD history survives long streams without losing dependencies`) exige que a história sobreviva. Reproduzido na nuvem (o cabeçalho é puro; `native_semaphore.cpp` compila sozinho: 7 casos, 1 falha, a asserção de `:128`): depois de 8192 QMDs, `Inspect(completed).flags == 0` (esperado 7) e, pior, **um novo `Signal(completed, 2, ...)` num QMD já completo e despejado executa de novo**: `releases` sobe de 8192 para 8193 (sonda: `/tmp/qmdprobe`; uma segunda release/despacho do mesmo QMD). A entrada que tem dependência diferida (`deferred != 0`) sobrevive, como a poda pretende. Os dois lados vêm do `0b1ba0d` juntos, então o teste nunca passou. |

**Decisão pedida (G3 `native_semaphore.cpp`):** não alterei o teste (mudá-lo para `flags == 0` e `releases == 8193`
codificaria uma dupla execução) nem a produção. Opções para o desenho: (1) manter a poda e aceitar a reexecução de um
QMD já completo cujo estado foi despejado (o guest normalmente não ressinaliza um QMD terminado; o teste passa a
documentar o limite); (2) podar só estados completos **sem** uma geração/identidade que impeça reexecução (por exemplo,
guardar só o endereço e um contador, ou podar por idade); (3) subir o limite e declarar o custo de memória. A escolha
mexe em quando uma dependência de QMD libera ou executa de novo, então é contrato.

### G4 `calibration_configuration_job.cpp:129`

A lógica **passa** na nuvem: o caso, o `udp_client.cpp` e o `udp_protocol.cpp` reais, o servidor falso e o boost.asio
compilados e rodados no Linux (6 asserções), com a UDP de loopback. O job só depende do soquete (nenhum `Settings`); no
Windows o `status` fica no valor inicial (a callback nunca roda: nenhum datagrama chegou em 10 s). **Classificação:
ambiente, hipótese forte e ainda não confirmada no Windows** (firewall/pilha UDP de loopback). O caso ficou com as tags
`[.][udp-local]` (fora de `~[.]`, com o motivo escrito no arquivo); para confirmar: `tests.exe "[udp-local]"` com o
prompt do firewall permitido. Se passar, a causa é o firewall e basta documentar; se continuar falhando, é defeito do
Windows no job e a tag sai.

### Fechamento do T1 pelo codador

G1 (menos o SIGSEGV, só por leitura) e G2 estão resolvidos por teste velho; G3 tem um item aberto que é contrato
(`native_semaphore.cpp:128`, acima); G4 está escondido com motivo. `tests.exe "~[.]"` deve falhar **só** nos três
`[!shouldfail]` e, até a decisão do G3, em `native_semaphore.cpp:128`. Observação fora do pedido, sem mudança: nenhuma.


## T1.2 Conferência do planejador e rascunho do desenho do G3 (2026-11-08, árvore `1aed63a`)

**Conferência (por leitura, sem repetir harness; contagens coerentes):** produção não mudou (`git diff --name-only
71875a5..1aed63a` só tem testes, ferramentas e docs; o `gpu_device_memory_manager.h` do diff é o stub em
`tools/memory-tracker-harness/stub/`). G1, G2, G3 (`native_gpu_characteristics.cpp`) e G4 ficam como teste velho ou
ambiente, com a prova pedida. Riscos anotados pelo codador, sem defeito observado: `UpdatePagesCachedBatch` funde
faixas sobrepostas (`device_memory_manager.inc:665-669`, chamador único passa faixas disjuntas) e não há guarda para
`registered_processes` vazio. Ficam abertos no handoff do planejador.

### G3: desenho (rascunho do planejador; classe contrato; vai ao revisor em rodada única)

**Fatos (verificado, `native_qmd.h`):**
- Ação 3 sempre relê o QMD e o executa de novo (`:57-68`); ação 2 só lê se `!state.loaded` (`:57`). Num QMD com estado
  guardado e `completed`, a ação 2 marca `scheduled` e não executa (`:79`).
- A poda (`:48-54`) apaga **todos** os estados `completed && deferred == 0` quando o mapa chega a 4096 e chega um
  endereço novo. Depois disso, uma ação 2 num QMD já completo encontra estado novo, relê e **executa de novo**: releases
  repetidos (`:96-106`), inclusive os de soma (`:88-90`), e o QMD dependente encadeado de novo (`:108-112`).
- As ações 7/12 num QMD descartado caem em `deferred` (`:74`) como num completo guardado: mesmo efeito. A única
  divergência é a ação 2.
- O descritor (64 palavras, 256 B) é relido na execução (`:81-82`); depois de `completed` ele não é usado.

**Semântica de referência:** a do estado guardado (a do teste `native_semaphore.cpp:110-128`): ação 2 num QMD cujo
último estado é completo não executa; ação 3 executa. Hipótese sobre o hardware não confirmada; é a semântica que o
código tem sem poda, e a poda não deve mudá-la em silêncio (AGENTS 5.1).

**Mecanismo proposto:**
1. Separar o QMD completo do descritor: ao completar sem `deferred`, o endereço passa para um conjunto compacto de
   completos (`unordered_set<Address>` ou equivalente) e sai do mapa de estados; `Inspect` de um endereço nesse
   conjunto devolve `loaded|scheduled|completed` (7), como hoje; uma ação 2 sobre ele é no-op; ação 3, 7 ou 12 o tira do
   conjunto e segue o caminho atual (3 relê e executa; 7/12 viram `deferred` num estado não carregado, como hoje).
2. A poda de 4096 deixa de existir para os completos (eles não ficam mais no mapa). O mapa de estados só guarda QMDs em
   curso (carregados não completos ou com `deferred`).
3. Limite do conjunto de completos (por exemplo 65536 endereços, ~algumas centenas de KB): ao passar, esvaziar o
   conjunto, **contar** e emitir um Warning uma vez por sessão com o total. A perda de semântica fica visível, não
   silenciosa. O limite exato vai no desenho fechado.
4. Contador do número de QMDs completos e de esvaziamentos no relatório do BackStats (só com estatística ligada).

**Testes:** o caso `native_semaphore.cpp:110-128` passa sem mudar as asserções (flags 7 depois de 8192 QMDs; ação 2
não reexecuta: `releases` fica 8192); caso novo: ação 3 num completo executa de novo; caso novo: esvaziamento no
limite conta e avisa. Mutações: poda do conjunto a cada novo endereço; ação 2 tratada como 3; `Inspect` de completo
devolvendo 0.

**Custo:** ao completar, um `erase` no mapa e um `insert` no conjunto (por QMD de compute, não por draw). Sem A/B
(fora do caminho quente), entra na próxima medição conjunta.

**O que derrubaria:** evidência de que o hardware executa de novo um QMD completo na ação 2 (então a referência muda e
a poda vira irrelevante), ou um jogo com mais de 65536 QMDs distintos completos em uso (o limite sobe ou vira por idade).

**Perguntas ao revisor:** (a) a semântica de referência é aceitável como hipótese declarada? (b) o esvaziamento total
no limite é preferível a uma poda por idade (FIFO), que manteria os recentes ao custo de uma fila?
