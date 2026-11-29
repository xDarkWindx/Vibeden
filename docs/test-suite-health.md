# Saúde da suíte `tests.exe`

Estado da suíte completa (`tests.exe "~[.]"`) e o item T1. Um teste quebrado não protege; um caso que espera rejeição e
recebe aceite pode esconder tradução errada. Cada falha se resolve com evidência: ou a produção está errada (corrigir,
pela classe do efeito), ou o teste ficou velho depois de uma mudança deliberada (atualizar o teste citando a mudança).

**T1: `encerrado`** (T1.9: 772 casos, 769 passam, 3 `[!shouldfail]`). A primeira execução, os relatos, o desenho do G3, os
pareceres e o A/B (T1, T1.1, T1.3 a T1.6, T1.8) estão em `history/test-suite-health-record.md`. Ficam o que segue aberto
(T1.7, `[udp-local]`) e o fechamento (T1.9).

## T1.7 G4: causa no teste, não no firewall (planejador, 2026-11-08)

`tests.exe "[udp-local]"` no Windows (build `fe77932`) continuou falhando: status 0, 1 de 2 asserções. **Retirada** a
hipótese do firewall (T1.1): o servidor falso abria o socket no endereço curinga (`udp::endpoint(udp::v4(), 0)`) e
`GetHost()` entregava `0.0.0.0` ao job, que mandava os pedidos para lá. O Linux entrega um datagrama para `0.0.0.0` a um
socket local; o Windows não. Verificado por leitura do teste; o comportamento das pilhas é conhecimento geral, não
medido aqui. `bbe242c`: o servidor abre em `address_v4::loopback()`. Classe mecânica (o comportamento esperado do teste não
muda). O caso continua com `[.]` até passar no Windows; aí a tag `[.]` sai e ele volta à suíte padrão.

## T1.9 Suíte completa no Windows: T1 fechado (2026-11-08)

`tests.exe "~[.]"` (MSVC, build do Main depois de `fe77932`; relatado pelo usuário, sem zip): **772 casos, 769 passam,
3 falham como esperado** (os `[!shouldfail]`), 0 falhas. Inclui o antigo SIGSEGV do `DeviceMemoryManager` (G1, causa
antes só por leitura, agora o caso passa), a história longa de QMD (`native_semaphore.cpp:128`, G3) e o
`native_shader.cpp` completo. O caso `[udp-local]` segue fora (pendência baixa). **T1 fechado; marco vencido.**

**Testes fora do `CMakeLists.txt` (revisão de rotina de 2026-11-12, Rot-D6):** `src/tests/video_core/fence_manager_deferred.cpp` e
`src/tests/video_core/query_publication.cpp` só são compilados pelos harnesses (`query-publication-harness`), não pelo
`tests.exe`. É de propósito enquanto dependerem de fakes do harness; quem os puser no `tests.exe` tira esta nota.

## Mutante sobrevivente `bad-alias-resets-others` (planejador, 2026-11-29)

No `tools/policy-harness/mutants.py`, sobrevive já na base `bc856fc9`, e a bateria inteira do script para nele (visto
na troca do padrão do `macro_query_reads`, `critical-path-study.md` 10.84). Estado: `aberto`; falta um caso que o
derrube ou a prova de que é equivalente.

**`storage-cache-harness` não compila no `dev`** (visto em `e6682bb9`, 2026-11-29): o `recipes.h` extraído do
`buffer_cache.h` não acha `NoteGuestWrite`, `FindPageMemoEntry`, `ClearUniformKeep` e a nova assinatura de
`SynchronizeAndMarkStorageBinding`; os substitutos (`fakes.h`) ficaram atrás do Lote 1. Estado: `aberto`; até lá,
entrega que toca o `buffer_cache.h` diz que ele não rodou.
