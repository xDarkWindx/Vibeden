# O1c B2 — execução das mutações com classificação comum

Codador, 2026-11-08. Base `0f074c7`, código/testes `6f6c25b`. Revisar só o delta B2 da seção 1 da fila.
Comando: `sh tools/nx2-audio-harness/mutants.sh`; GCC 14.2, Catch2 3.7.1, `-O2`, dependências locais fora do git.
`mutants.sh` só chama `mutants.py`, que usa `tools/common/header_mutants.py` e portanto
`tools/common/catch2_executor.py`. O executor comum não foi alterado. Cada compilação usa uma cópia do header;
fonte de produção intacto. Warnings `-Wall -Wextra`, sem `-Werror` (mutantes podem deixar parâmetros sem uso).
Falha de compilação continua fatal; nunca é kill.

**Rodada final:** controle **0/13**, **20/20** mutações aplicadas/compiladas/derrubadas, **21** combinações por
CHECK/REQUIRE, 13 casos isolados por mutação (**260** execuções, além dos 13 controles sem mutação).
Executor **10/10**; protocolo de saída observado **42/42**, controles sintéticos de fixed42/count/status fatal Windows
passaram. Os controles reais recusaram sinal sem asserção, sinal após CHECK, exceção, caso sem asserção, seleção vazia
e binário ausente; CHECK/REQUIRE e dois CHECKs falsos classificados normalmente.

**Sondas negativas adicionais:** compilador `/bin/false` → runner status **2**, sem linha de conclusão;
`invalid-mutant` → **2** depois do controle 0/13, sem conclusão. `list_cases` recusou uma enumeração vazia com status 0
e outra não vazia com status 1. A primeira tentativa com `-Werror` também parou por parâmetro tornado sem uso pelo
mutante (não contada como kill); warnings ajustados antes de executar os 20.

**Determinismo dos ensaios:** os 20 substitutos originais também foram reexecutados com o executor comum e produziram
20 falhas de asserção, mas essa rodada não é a evidência final: o mutante mono podia ler além dos dois samples e
`std::isfinite(value) → true` podia converter NaN para inteiro. O teste mono agora oferece um terceiro sample sentinela,
sem alterar os dois frames pedidos; o mutante `float-nonfinite-kept` substitui não finitos por 0.5 antes de converter,
produzindo incorretamente 16384 em vez de silêncio, com comportamento definido. O fixture de nome longo também inicia
o bloco com 0xAA para que retirar o clear não leia bytes indeterminados. Os outros 19 substitutos foram mantidos.
Após esses ajustes, os 20 foram compilados e executados novamente; tabela abaixo é **dessa rodada final**.

| Mutação | Casos que a derrubaram por asserção (cada um isolado) |
| --- | --- |
| `filled-no-modulo` | `nx2 sysmix: ring fill level wraps modulo frames + 1` |
| `free-off-by-one` | `nx2 sysmix: ring fill level wraps modulo frames + 1` |
| `indices-allow-capacity` | `nx2 sysmix: indices at or past the capacity are invalid` |
| `split-never-wraps` | `nx2 sysmix: a ring read is at most two pieces` |
| `buffer-wrap-unchecked` | `nx2 sysmix: the buffer must hold both index words and not wrap` |
| `buffer-size-unchecked` | `nx2 sysmix: the buffer must hold both index words and not wrap` |
| `buffer-align-unchecked` | `nx2 sysmix: the buffer must hold both index words and not wrap` |
| `open-forgets-empty-slot` | `nx2 sysmix: OpenStream needs the whole ring inside the buffer` |
| `open-frames-unbounded` | `nx2 sysmix: OpenStream limits` |
| `open-channels-unbounded` | `nx2 sysmix: OpenStream limits` |
| `data-offset-flag-ignored` | `nx2 sysmix: OpenStream needs the whole ring inside the buffer` |
| `owed-drops-fraction` | `nx2 sysmix: owed frames carry their fraction` |
| `float-scale` | `nx2 sysmix: float is clamped, non finite is silence` |
| `float-nonfinite-kept` | `nx2 sysmix: float is clamped, non finite is silence` |
| `mono-not-duplicated` | `nx2 sysmix: mono plays on both sides` |
| `output-sample-rate-any` | `nx2 sysmix: OpenStream limits` |
| `props-zero-channels` | `nx2 sysmix: the device property block carries what the sdk reads` |
| `props-zero-device-id` | `nx2 sysmix: the device property block carries what the sdk reads` |
| `props-not-cleared` | `nx2 sysmix: the device property block carries what the sdk reads`; `nx2 sysmix: a name longer than the field keeps its terminator` |
| `name-unterminated` | `nx2 sysmix: a name longer than the field keeps its terminator` |

**Regressão final:** `ASAN_OPTIONS=detect_leaks=0 sh tools/nx2-audio-harness/run.sh`: ring 13 casos/56 asserções ×6
(`-O2` e ASan+UBSan, declarada/seeds 11/12); lifecycle 2/106 ×6 (`-O2` e ASan+UBSan, seeds 1/11/12), tudo saída 0.
Sanitizers não foram usados nos binários mutantes; vazamento não medido. Sem build MSVC, kernel/IPC/timer/sink reais,
jogo ou A/B: delta de ferramenta/teste; os gates Windows do O1c.2 permanecem.
