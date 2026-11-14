# Registro de `test-suite-health.md`

Seções movidas de `docs/test-suite-health.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/test-suite-health.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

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

