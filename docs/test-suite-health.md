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
