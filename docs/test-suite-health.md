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

## T1.3 Revisão do diff T1 e do rascunho G3 (2026-11-08, árvore `f80cc4e`)

Rodada única, conforme AGENTS 2. Partes independentes: o diff localizado não implementa o contrato G3.
**Veredito T1:** `0353c3f`, `a6356c6` e `f7aa855` aprovados com as deixas abaixo;
`14bb338` tem os testes aceitos por leitura, mas a entrega fica **[B] pelo harness** (T1-B1).
**Veredito G3:** **ajustar antes do fechamento**, bloqueantes G3-B1–B3 juntos abaixo.
Não houve mudança de produção nesta revisão.

### Todos os bloqueantes

- **[B] T1-B1 — o harness pode validar objetos antigos depois de mudança ou erro.**
  `tools/native-shader-harness/ir_suite.sh:35-38` só compara o `.cpp` com o `.o`: mudar um cabeçalho do IR/frontend
  não recompila seus consumidores. Além disso, `g++ ... || echo "FAILED ..."` transforma erro de compilação em
  sucesso do subprocesso/xargs. Com um objeto anterior ainda presente, o link de `:41` e os testes podem passar
  usando código anterior. `ir_mutants.py:42-51` também reutiliza esses objetos, sem verificar a árvore/dependências.
  É falha de validação, não só desempenho do build: viola a exigência de testar a correção presente (AGENTS 5.3).
  **Sonda dirigida**, motivada por essa leitura: TU mínimo com a mesma condição de rebuild, um objeto válido e um
  consumidor que exige o valor antigo. Depois de alterar apenas o cabeçalho, consumidor sai **0**; depois de trocar
  o `.cpp` por código que não compila, aparece `FAILED`, o laço sai **0** e o consumidor ainda sai **0** com o objeto
  antigo (GCC 14.2.0). Não é execução do harness completo nem prova de que o relato usou objetos velhos.
  Para encerrar: o harness e o runner de mutantes precisam garantir objetos da árvore/dependências atuais e recusar
  qualquer compilação necessária que falhe, sem reutilizar restos. Conferir os dois cenários, sem exigir uma nova
  rodada de todas as suítes por hábito.

- **[B] G3-B1 — retirar o estado completo em 7/12 muda a referência escolhida.**
  O passo 1 do rascunho (`T1.2:153-156`) diz que 7/12 passam a um estado **não carregado** “como hoje”. Hoje,
  `src/video_core/native_qmd.h:71-73` só acumula `deferred`, preservando `loaded/scheduled/completed`; uma ação 2
  posterior não relê (`:57`) nem executa (`:80`). Se o estado virar não carregado, a mesma ação 2 relê, incorpora
  o deferred (`:65-68`) e pode passar a esperar ou retornar underflow, em vez de permanecer completo. `Inspect`
  também deixa de devolver flags 7 imediatamente após 7/12. A equivalência pontual de somar em `deferred` não
  estabelece equivalência das próximas ações.
  **Sonda dirigida no cabeçalho atual**, motivada por essa contradição: `3→7→2` e `3→12→2`, mesmo endereço,
  descriptor sem dependências e com um release. Cada sequência termina sem erro, com **2 leituras, 1 release,
  flags 7→7**, deferred respectivamente **-1→-1 / +1→+1**. É referência de software, não medição de hardware.
  Fechar a tabela de transições preservando esse comportamento e os sinais anteriores à primeira carga; os testes
  precisam cobrir as sequências, `Inspect` intermediário e a próxima ação 3. Incluir a falha de releitura da ação 3:
  hoje ela retorna em `:58` antes de apagar o estado completo; remover a identidade antes da leitura também mudaria
  uma ação 2 seguinte. Não se escolhe aqui a representação que atende ao contrato.

- **[B] G3-B2 — Warning não torna exata a perda de identidade no limite.**
  O passo 3 (`T1.2:159-161`) repõe em 65536 o mecanismo que motivou o item em 4096: após o esvaziamento, ação 2
  encontra entrada nova e pode despachar/publicar releases/encadear novamente (`native_qmd.h:55-68,80-119`).
  Releases de soma são efeitos acumulativos reais (`src/video_core/engines/kepler_compute.cpp:169-174`).
  Isso viola a própria referência e AGENTS 4 (comandos em modo exato); contar/avisar resolve visibilidade, não
  execução duplicada. FIFO também esquece identidades e não resolve essa invariante sem evidência de aposentadoria.
  O fechamento precisa definir o comportamento no limite sem executar novamente trabalho já completo por perda de
  histórico, ou um erro explícito antes dessa perda/efeito. Testar antes/no/depois do limite, inclusive ação 2 sobre
  um endereço antigo com release de soma e dependente, não só a emissão do aviso.

- **[B] G3-B3 — falta a validação exigida para mudança de padrão.**
  `T1.2:169-170` dispensa A/B só por ser compute, não draw. O caminho é chamado por PCAS
  (`src/video_core/engines/kepler_compute.cpp:153-159`) e despacha trabalho (`native_qmd.h:99`); não há medida de sua
  frequência que prove que está fora do caminho quente. Além disso, o G3 muda o padrão do scheduler, sujeito a
  AGENTS 4 e ao fluxo de contrato de AGENTS 2. Registrar no fechamento build/testes Windows e A/B contra o pai da
  futura mudança em uma cena que exercite QMD nativo, com configuração e resultado funcional; pode ser na próxima
  medição conjunta, sem três jogos por hábito. Esta exigência é do G3 de produção, não do diff T1 de testes.

### T1: evidências de aceite e deixas

- **[D] `0353c3f`: aprovado, SIGSEGV ainda só por leitura.** O dublê agora aplica as faixas e conta uma chamada de
  lote; corresponde ao chamador real `word_manager.h:277-297`. O caso reescrito exige as três baixas imediatas,
  páginas corretas e ausência de nova publicação no flush, coerente com `:120-143,239-259`; não se afrouxaram os
  outros sete contadores. O caso novo confere três faixas disjuntas em um lote. A extração contém **31 casos** e o
  stub só fornece os tamanhos de página; este harness **não** usa `--unresolved-symbols=ignore-all`.
  `RegisterProcess(nullptr)` elimina o acesso ao deque vazio por leitura (`core/device_memory_manager.inc:545-555,
  575-587,599-601`), mas não reproduzi o crash nem compilei esse caso. O comentário que diz “crashed this case” não
  transforma essa causa em diagnóstico medido: o relato corretamente a qualifica como hipótese.
- **[D] `14bb338`: provas das antigas rejeições aceitas, separadas do T1-B1.** AST de RZ com 2/4 componentes exige
  endereços consecutivos e `GetRegister RZ` no IR (`native_shader.cpp:1657-1695`); WARPSYNC bare exige SSY/SYNC/NOP
  e IR vazio para o NOP, mantendo rejeição do alcançado por BRA (`:2065-2099`); MOV imediato exige uma escrita do
  valor correto em R5 (`:3321-3346`); retorno ao abridor exige CFG finito e percursos 0/1/3 com pilha na junção e
  saída corretas (`:9616-9681`); U32 MIN exige `GlobalAtomicUMin32`, 25 pares, ponteiro completo e preservação de
  registradores/predicados (`:9103-9130`); TXQ exige a consulta e extração do componente 3 em R250, cópia correta e
  nenhuma escrita no segundo destino (`:9720-9766`). Nenhum `REQUIRE_FALSE` removido ficou apenas como aceite.
  Os sete padrões de mutante têm casamento único no cabeçalho atual, assim como os dois do tracker.
- **[D] ligação parcial do IR:** `ir_suite.sh:7-9,41` e `ir_mutants.py:51` ignoram símbolos ausentes, incluindo
  backend SPIR-V, Settings e logger. Aceitável como harness **parcial** dos casos selecionados, não build do
  recompiler/emulador nem validação de todos os casos do arquivo. Alcançar um símbolo omitido é falha de execução
  (não necessariamente SIGSEGV em toda configuração); o executor comum não conta crash/throw como kill.
  `header_mutants.py` preservou `exercise` por AST e os defaults de compilação anteriores; só acrescentou argumentos
  opcionais de includes/compile/link. O relato das repetições dos outros runners é coerente; não os repeti.
- **[D] `a6356c6`: aprovado.** O teste agora exige despacho tentado antes do release, flags completas e resultado
  “skipped”, coerente com `native_qmd.h:99-123` e remoção da variável em `38b464b`. Sucesso e RejectShaderDispatch
  continuam separados; isso não resolve nem aprova a poda do outro G3.
- **[D] `f7aa855`: aprovado como exclusão provisória, não diagnóstico de firewall.** `[.][udp-local]` mantém o caso
  executável explicitamente e registra a dependência de ambiente. Linux passar não prova a causa Windows.
  `tests.exe "[udp-local]"` ainda precisa confirmar; T1.1:117 (“se passar, a causa é o firewall”) é forte demais:
  uma passagem isolada só confirma aquela execução, sem isolar a causa. Se persistir a falha com rede permitida,
  investigar o job no Windows e rever a exclusão, conforme já previsto.

### G3: respostas (a)/(b) e deixas para o fechamento

- **[D] (a): sim**, a semântica sem poda pode ser a referência provisória de compatibilidade, explicitamente
  **hipótese de hardware**. Não basta o legado para declarar exatidão do hardware; a evidência que a derrubaria
  permanece a indicada em T1.2. Corrigir “ação 3 sempre executa”: ela reinicializa pela leitura e só executa se as
  dependências permitirem (`native_qmd.h:57-81`). A separação do descritor é viável, condicionada às transições/erros
  preservados em G3-B1.
- **[D] (b): não prefiro esvaziamento total nem FIFO com os fatos atuais**, por G3-B2. Não há prova de que o QMD
  esquecido não possa voltar numa ação 2. A decisão de representação/política que cumpra a invariante cabe ao
  fechamento, sem criar outra rodada de desenho fora dos gatilhos de AGENTS 2.
- **[D] memória e diagnóstico:** 65536 endereços somam 512 KiB só de payload, antes de buckets/nós/alocador de um
  `unordered_set`; “algumas centenas de KB” não é estimativa do consumo real. O mapa com pendências também não
  fica limitado por esse teto. Fechar escopo e lifetime de contador/Warning: há scheduler por address space no
  NativeMacroContext (`macro.h:270-275`) e fallback por engine (`kepler_compute.h:257`); isso não define sozinho
  “uma vez por sessão”. Preservar a posse existente e publicar estatísticas pelo contrato do BackStats, com guarda
  ligada, sem introduzir leitura concorrente direta do conjunto/mapa. Nenhuma corrida nova foi demonstrada aqui.

### Verificação e o que fica para Windows

Leitura independente do diff, T1.1/T1.2 e caminhos citados; conferência das contagens do relato (tracker **31/211**,
IR **12/729**, controles **0/31 e 0/9**, kills **1/9** e **1/1/1/1/2/1/1**, respectivamente); padrões únicos e
`exercise` comum inalterado por AST. As duas sondagens dirigidas acima respondem a suspeitas concretas, não repetem
as suítes. Tentativa de O2 do tracker **parou na compilação** por ausência de
`boost/unordered/unordered_flat_map.hpp` nesta sessão; **nenhum caso executado nessa tentativa**, sem crédito de
passagem. Sanitizers/mutantes e IR completo não repetidos (relato coerente; suspeita isolada no build e na transição,
respondida pelas sondagens). `git diff --check` limpo.

Windows T1: build e `tests.exe "~[.]"`, incluindo o antigo SIGSEGV, arquivo nativo completo e caso ajustado de QMD;
antes do conserto G3, continua esperada a falha de `native_semaphore.cpp:128` além dos três `[!shouldfail]`.
Rodar `[udp-local]` separadamente e registrar o resultado/ambiente. Não se pede jogo/A/B para esses testes e ferramentas.
G3 de produção ainda não está autorizado por este rascunho; fechamento deve incorporar os bloqueantes e os gates de
G3-B3. Sem MSVC, jogo ou A/B nesta revisão.

## T1.4 Desenho fechado do G3 (planejador, 2026-11-08, árvore `d3b6069`)

Substitui o rascunho de T1.2 e incorpora G3-B1–B3 e as deixas de T1.3. A representação ficou para o fechamento (T1.3,
resposta (b)); não volta ao revisor antes de codar. Classe contrato.

**Fato que decide (verificado):** o `descriptor` guardado em `State` (`native_qmd.h:127`) nunca é usado entre chamadas:
na carga ele é lido e usado na mesma iteração (`:58-68`) e na execução é relido antes de usar (`:84-85`). `Inspect` não o
expõe. Sem ele, o estado é `dependencies`, `deferred` e três `bool`.

**Referência (hipótese de hardware, provisória, T1.3 (a)):** a semântica sem poda. Correção do rascunho: a ação 3 relê
e reinicializa o estado; executa só se as dependências permitirem (`:57-81`).

**Mecanismo:**
1. `descriptor` sai de `State` e vira variável local da iteração, lida nos mesmos dois pontos e com as mesmas falhas
   ("unmapped QMD" antes de tocar o estado). **Todas as transições ficam idênticas às de hoje sem poda**: mesmo mapa,
   mesmos campos, mesma ordem; 7/12 continuam somando em `deferred` num estado completo sem mudar `loaded/scheduled/
   completed` (G3-B1).
2. A poda de `:48-54` é removida. Nenhuma identidade de QMD é esquecida.
3. Limite rígido do mapa (`kMaxQmdStates`, parâmetro do construtor com padrão fixo; o codador mede `sizeof` do nó e
   escolhe o padrão para no máximo ~32 MiB no pior caso, e registra a conta). Um endereço **novo** com o mapa cheio faz
   `Signal` devolver `"QMD history limit"` **antes** de criar estado, ler ou liberar qualquer coisa: erro explícito
   antes da perda, nunca reexecução (G3-B2). Endereços já presentes seguem funcionando.
4. Em `kepler_compute.cpp`, esse erro entra no mesmo tratamento limitado de log do "dispatch skipped" (as primeiras 32
   e depois 1 a cada 1024) e não gera os dumps de QMD/macro por chamada. Nada de contador novo no BackStats nem leitura
   concorrente do mapa: a posse continua a de hoje (um scheduler por address space em `macro.h:270-275`, fallback por
   engine em `kepler_compute.h:257`).

**Testes (`native_semaphore.cpp`, arquivo puro, roda na nuvem):**
- o caso `:110-128` passa **sem mudar as asserções**;
- transições: `3→7→2` e `3→12→2` no mesmo endereço, sem dependências e com um release: 2 leituras, 1 release, flags 7
  antes e depois, `deferred` −1 e +1 (os valores da sonda de T1.3), `Inspect` conferido no meio; depois uma ação 3:
  relê, incorpora o `deferred` e executa ou espera conforme as dependências;
- sinais antes da primeira carga (7/12 e depois 3), como hoje;
- falha de releitura na ação 3 de um completo: devolve "unmapped QMD" e o estado completo continua (uma ação 2 seguinte
  não executa);
- limite (construtor com limite pequeno): antes, no e depois do limite; endereço novo devolve "QMD history limit" sem
  leitura nem release; endereço antigo completo com release **de soma** e QMD dependente, ação 2: não reexecuta;
- mutações: poda de volta; ação 2 tratada como 3; erro do limite depois de criar o estado; `deferred` zerado ao completar.

**Validação (G3-B3):** build MSVC e `tests.exe "~[.]"` sem falhas além dos três `[!shouldfail]`; A/B contra o pai da
mudança na próxima medição conjunta, FE com estatística ligada no ponto de medida (FE usa compute nativo, ver
`native-shader-gaps.md` S1), conferindo também que nenhum "QMD history limit" aparece no log.

**O que derrubaria:** evidência de hardware de que a ação 2 reexecuta um QMD completo; um jogo que alcance o limite.

## T1.5 Resultado do codador: T1-B1 e G3 (2026-11-08, base `21c1f7b`)

### T1-B1 (`cae1b51`, localizada)

`ir_suite.sh` agora gera um Makefile com `-MMD` (um cabeçalho alterado recompila seus consumidores), cada receita apaga o
objeto antes de compilar, qualquer compilação que falha derruba o script (`make` sem `|| echo`), objetos fora da lista
ou sem arquivo `.d` (anteriores ao rastreio) são apagados, e o `ir_mutants.py` primeiro constrói os objetos
(`NATIVE_IR_BUILD_ONLY=1`) e se recusa a rodar se isso falhar. O link mostra o erro em vez de descartá-lo.
**Os dois cenários da sonda do revisor, sobre a árvore real (não a sonda mínima):**
(1) acrescentar uma linha em `frontend/ir/reg.h` → saída 0 e o consumidor `ir_emitter.cpp.o` **foi recompilado** (mtime
mais novo); (2) acrescentar código inválido em `frontend/ir/condition.cpp` → `make` falha, saída **2**, o objeto antigo
**foi removido** (não sobra nada para ligar), o `ir_suite.sh` completo também sai 2 e o `ir_mutants.py` termina com
`EXECUTOR ERROR: the IR objects do not build`. Depois de restaurar os arquivos: `ir_suite.sh` 12 casos / 729
asserções passam. Não repeti as mutações do G2 (as regras dos mutantes não mudaram; só a origem dos objetos).

### G3 (`99cfb8e`, `b194d47`; contrato, desenho T1.4)

**Mecanismo, como fechado:** o `descriptor` saiu de `State` (local da iteração, lido nos mesmos dois pontos e com as
mesmas falhas); a poda foi removida; limite rígido `kMaxQmdStates` como parâmetro do construtor
(`NativeQmdScheduler(std::size_t max_states = kDefaultMaxStates)`); endereço **novo** com o mapa cheio devolve
`"QMD history limit"` **antes** de criar estado, ler ou liberar. `kepler_compute.cpp` registra o erro com o mesmo limite de
log do "dispatch skipped" (32 primeiros, depois 1 a cada 1024; o texto do "skipped" ficou idêntico) e sem os dumps.
Sem contador no BackStats; a posse dos schedulers não mudou (`macro.h:270-275`, `kepler_compute.h:257`).
**Todas as transições ficaram idênticas** às de antes da mudança: sonda diferencial com o cabeçalho anterior como
oráculo, 20 000 sequências de 40 chamadas aleatórias (ações 0, 1, 2, 3, 5, 7, 12, descritores com 0–2 dependências,
dispatch, releases de soma, QMD encadeado, falhas de leitura/dispatch), 8 endereços: **800 000 chamadas, 0 diferenças**
(retorno, leituras, despachos, releases e `Inspect` de todos os endereços após cada chamada); a mesma sonda com o
`deferred` descartado ao receber sinal em estado completo acusa 709 419 diferenças, então ela enxerga a diferença. Foi
uma sonda de scratch (`/tmp`), não entra no repositório.
Nenhuma transição precisou mudar; nada a reportar com arquivo:linha.

**Limite (padrão escolhido e conta).** `sizeof(State)` = **12 B** (antes, com o `descriptor` de 64 palavras, 268 B +
chave 8 B = 276 B por entrada); `sizeof(std::pair<const u64, State>)` = **24 B**; `sizeof(NativeQmdScheduler)` = 64 B
(libstdc++, GCC 14.2, x86-64). Medido: 262 144 entradas ocupam **14,7 MiB = 59 B por entrada** (nó de 32 B mais malloc e
baldes). Padrão **2^18 = 262 144 endereços** por scheduler; com uma estimativa conservadora de 128 B por entrada (o nó de
lista do MSVC é maior) são **32 MiB no pior caso por address space**. Há um scheduler por address space
(`macro.h:272`), então o total é esse valor vezes os address spaces ativos. É um limite, não uma estimativa de uso: o
FE usa um número muito menor de QMDs; se algum jogo chegar a ele, o log mostra "QMD history limit" (a validação abaixo
confere que não aparece).

**Testes** (`native_semaphore.cpp`, puro, roda na nuvem): o caso `Shared native QMD history survives long streams...`
passa **sem mudar as asserções**. Novos (5): sinais 7/12 em QMD completo (`3→7→2` e `3→12→2`: 2 leituras, 1 release,
flags 7 antes e depois, `deferred` −1/+1, `Inspect` no meio; depois uma ação 3 relê, incorpora o `deferred` e dá
"underflow" ou espera); sinais antes da primeira carga (12, 12, depois 3 e 7 com contagem); falha de releitura na ação 3
de um completo ("unmapped QMD", estado completo preservado, ação 2 seguinte não executa); limite com 2 entradas
(antes e no limite: A com **release de soma** encadeia B; endereço novo recusado sem leitura/estado/release, duas vezes;
depois: ação 2 em A não reexecuta nem soma de novo nem reencadeia; sinais e uma ação 3 deliberada em endereços
conhecidos seguem); limite 1 (o QMD encadeado novo é recusado **depois** dos efeitos do primeiro: o aviso do desenho
vale só para o endereço da requisição, não para a cadeia). Total do arquivo: **12 casos / 8865 asserções**, passam
(`-O2`, `-Wall -Wextra` sem avisos). Também compilado e passando o caso de `native_gpu_characteristics.cpp`
(`Native compute QMD*`, 11 asserções) com o construtor novo.
**Mutantes** (`tools/qmd-harness/mutants.sh`, executor comum; controles 10/10, controle sem mutação 0/12): poda de volta
**3/12**, ação 2 como 3 **4/12**, erro do limite depois de criar o estado **1/12**, sinal em estado completo descartado
(o "deferred zerado" do desenho, implementado onde a mutação muda o resultado) **4/12**; todas por asserção.

**Não compila na nuvem:** `kepler_compute.cpp` (o trecho de log do erro novo; a compilação do `native_qmd.h` pelo
`macro.h` foi checada com um holder mínimo, o `std::unordered_map<u64, NativeQmdScheduler>` default-constrói).
**Windows (G3-B3):** build MSVC e `tests.exe "~[.]"` sem falhas além dos três `[!shouldfail]` (o `native_semaphore.cpp:128`
deve passar); A/B contra o pai (`21c1f7b`) na próxima medição conjunta, FE com estatística ligada no ponto de medida,
conferindo que não aparece "QMD history limit" no log; custo esperado desprezível (o mapa só cresce com QMDs distintos e
o estado é 23 vezes menor; a leitura do descritor continua nos mesmos dois pontos).


## T1.6 Revisão dos deltas T1-B1 e G3 (2026-11-08, árvore `18849a3`)

**Veredito: diffs aprovados, sem [B] novo.** `cae1b51` encerra T1-B1; `99cfb8e` e `b194d47` cumprem o
fechamento T1.4 (`21c1f7b`). `18849a3` tem relato e contagens coerentes, com as qualificações [D] abaixo.
G3-B1/B2 foram resolvidos no código; G3-B3 foi incorporado ao plano de validação, mas **Windows/A/B ainda pendem**.
Não é marco vencido nem liberação do `main`. Não se reabriu o restante do T1.

- **[D] `cae1b51`: aprovado quanto a T1-B1.** `ir_suite.sh:37-59` gera dependências `-MMD`, inclui os `.d`, remove
  objetos sem rastreio/fora da lista e apaga objeto/dep antes de compilar. Erro do make agora interrompe o script;
  o runner chama esse build antes de recolher objetos (`ir_mutants.py:43-50`). Os dois cenários reais relatados em
  T1.5 atendem aos contraexemplos de T1.3; não repeti o build completo nem os mutantes sem outra suspeita de validade.
  A ligação continua parcial, conforme a ressalva de T1.3.
- **[D] saída do erro preliminar no runner.** O ramo novo `ir_mutants.py:48-49` usa `sys.exit(string)`, portanto sai
  **1**, enquanto seu docstring declara erros como **2** e o executor comum usa 2. Sondagem dirigida motivada por
  essa leitura: executar o script via runpy com só o subprocesso inicial substituído por retorno 2 imprime
  `EXECUTOR ERROR: the IR objects do not build; no mutation result is valid` e o processo sai **1**. Não simula a
  compilação nem repete a sonda real do codador; confere a tradução do status pelo wrapper. Uniformizar para 2 e
  atualizar o comentário antigo “Run ir_suite.sh once first”. **Não reabre T1-B1:** a rodada é recusada, não emite
  conclusão válida, não liga objetos e não conta erro como kill/pass. A diferença aqui é a categoria do status
  não zero, sem falso sucesso observado.
- **[D] `99cfb8e`: aprovado por leitura e O2 do cabeçalho.** `native_qmd.h:55-63` recusa endereço novo no limite
  antes do `operator[]`/leitura; conhecido segue acessível. Descriptor local nos mesmos dois pontos de leitura
  (`:63,89`), campos e ordem das transições mantidos; sem poda e sem acesso concorrente novo. Em particular, 7/12
  preservam loaded/completed e deferred (`:76-85`), e falha de releitura retorna antes de reinicializar o completo.
  `kepler_compute.cpp:187-214` mantém flag de falha, texto efetivo do skipped, limites de taxa e evita dumps do
  erro novo, como T1.4; **esse .cpp não compilou na nuvem**.
- **[D] `b194d47`: aprovado.** O caso antigo de história longa manteve suas asserções; os cinco novos cobrem as
  transições após completo, sinais antes da carga, releitura falha, fronteira do limite e cadeia parcial. Os quatro
  padrões de mutante têm casamento único e correspondem às falhas previstas no fechamento. Controle 0/12 e kills
  **3/4/1/4** do relato conferidos por leitura, não repetidos.
- **[D] escopo do limite:** a recusa é por **requisição da cadeia**, não transação de toda a chamada Signal.
  Um QMD anterior já pode ter despachado/liberado quando o próximo endereço é recusado. O teste com limite 1 e a
  qualificação em T1.5 tornam isso explícito; não é perda de identidade nem mudança das transições da referência.
  Ler comentários “before any read/state/release”, inclusive em `kepler_compute.cpp:207-208`, nesse escopo.
- **[D] memória e evidência:** 262144 é teto de **entradas** por scheduler; 32 MiB no MSVC continua estimativa
  conservadora, não pior caso de bytes medido/garantido pelo código. Os 59 B/entrada são medidos pelo codador na
  libstdc++; alocador, buckets e rehash podem mudar o pico. A sonda diferencial 800000/0 é evidência relatada do
  codador, não reproduzida nesta revisão e sem artefato versionado. Os testes persistentes continuam sendo a
  cobertura reproduzível das invariantes. Nenhuma dessas qualificações muda o teto nem exige outro mecanismo.

**Verificação independente superficial:** compilação `g++ -std=c++20 -Wall -Wextra -O2 -I src` do arquivo puro
`src/tests/video_core/native_semaphore.cpp`, GCC 14.2.0/Catch2 3.8.1: **12 casos / 8865 asserções**, passam, sem avisos.
Leitura de T1.4/T1.5, diff e registro; quatro padrões únicos; sonda isolada do status preliminar descrita acima.
Não repetidos IR completo, mutantes, sanitizers ou sonda diferencial: contagens coerentes, sem suspeita concreta que
os pedisse. `git diff --check` limpo. Sem build MSVC, jogo ou A/B na nuvem.

**Windows pendente, conforme T1.4/T1.5:** build e `tests.exe "~[.]"` sem falhas além dos três `[!shouldfail]`,
incluindo antigo SIGSEGV e história longa de QMD; `[udp-local]` explícito, mantendo a hipótese ambiental em aberto.
A/B G3 contra **`21c1f7b`**, FE no ponto de medida com estatística ligada, resultado funcional e ausência de
`QMD history limit` nos logs; pode entrar na próxima medição conjunta. Só depois dessas validações se decide o marco.

## T1.7 G4: causa no teste, não no firewall (planejador, 2026-11-08)

`tests.exe "[udp-local]"` no Windows (build `fe77932`) continuou falhando: status 0, 1 de 2 asserções. **Retirada** a
hipótese do firewall (T1.1): o servidor falso abria o socket no endereço curinga (`udp::endpoint(udp::v4(), 0)`) e
`GetHost()` entregava `0.0.0.0` ao job, que mandava os pedidos para lá. O Linux entrega um datagrama para `0.0.0.0` a um
socket local; o Windows não. Verificado por leitura do teste; o comportamento das pilhas é conhecimento geral, não
medido aqui. `bbe242c`: o servidor abre em `address_v4::loopback()`. Classe mecânica (o comportamento esperado do teste não
muda). O caso continua com `[.]` até passar no Windows; aí a tag `[.]` sai e ele volta à suíte padrão.

## T1.8 Rodada Windows do G3 (usuário roda, planejador analisa; 2026-11-08)

Zip `vibeden-logs-20261108-081408`. **A/B FE** (Pai `21c1f7b`, Main `fe77932`; diferença de produção = G3), `Release`,
estatística ligada, ponto de medida, alternado Pai/Main/Pai/Main (medido, usuário):

| Rodada | draws/s | µs/draw | FPS (FrameStats na janela) |
| --- | --- | --- | --- |
| Pai 1 | 76.907 | 10,715 | 25,9 / 20,7 / 19,8 / 20,2 |
| Main 1 | 75.329 | 10,996 | 23,6 / 19,4 / 20,0 / 20,1 |
| Pai 2 | 76.245 | 10,872 | 23,7 / 19,6 / 20,2 / 20,5 |
| Main 2 | 75.529 | 10,946 | 23,5 / 19,7 / 19,8 / 20,3 |

Main +1,6% em µs/draw (10,971 contra 10,794); variação entre rodadas do mesmo braço: Pai 1,5%, Main 0,5%. Dentro do
orçamento de 5%; não se atribui o +1,6% ao G3 (que tira memória e a poda, sem trabalho novo por QMD) sem mais rodadas.
**0** `QMD history limit`, **0** `Native QMD failed` nos quatro logs. Críticos só no `ForceStop` (pânico do jogo e
`memory_manager.cpp:296`), nos dois braços, como antes.

**Testes:** a rodada `tests.exe "~[.]"` de `fe77932` **não executou nada** ("No tests ran"): o filtro foi digitado no
menu com aspas simples, que viraram parte do filtro. A suíte completa no Windows continua pendente; vai no próximo
build (digitar `~[.]` sem aspas no menu, ou `tests -Filter '~[.]'` na linha de comando). `[udp-local]`: falhou em
`fe77932`, antes do conserto de `bbe242c`; **rebaixado a pendência baixa** por decisão do usuário (calibração de entrada
UDP, sem relação com o trabalho de GPU); o caso segue fora da suíte padrão com o motivo escrito.

## T1.9 Suíte completa no Windows: T1 fechado (2026-11-08)

`tests.exe "~[.]"` (MSVC, build do Main depois de `fe77932`; relatado pelo usuário, sem zip): **772 casos, 769 passam,
3 falham como esperado** (os `[!shouldfail]`), 0 falhas. Inclui o antigo SIGSEGV do `DeviceMemoryManager` (G1, causa
antes só por leitura, agora o caso passa), a história longa de QMD (`native_semaphore.cpp:128`, G3) e o
`native_shader.cpp` completo. O caso `[udp-local]` segue fora (pendência baixa). **T1 fechado; marco vencido.**

**Testes fora do `CMakeLists.txt` (revisão de rotina de 2026-11-12, Rot-D6):** `src/tests/video_core/fence_manager_deferred.cpp` e
`src/tests/video_core/query_publication.cpp` só são compilados pelos harnesses (`query-publication-harness`), não pelo
`tests.exe`. É de propósito enquanto dependerem de fakes do harness; quem os puser no `tests.exe` tira esta nota.
