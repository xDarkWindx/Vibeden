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

