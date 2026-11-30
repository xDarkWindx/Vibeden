# Vibeden documentation

## Project docs (Portuguese; rules for agents in [AGENTS.md](../AGENTS.md))

Mapa dos docs do projeto: **um assunto, um doc, uma linha aqui**. O estado de cada item está no quadro do topo do doc
da área. Um rótulo de seção que não está no doc está em `history/<doc>-record.md`, com o mesmo rótulo. Doc novo só para
assunto novo, com a linha aqui (`AGENTS.md` 10; `tools/docs-check` confere).

### Regras de uso dos docs e dos índices (de `AGENTS.md` 10)

- **Índices: consulte antes, atualize no mesmo commit.** Ninguém cria, procura ou pesquisa sem passar pelo índice, e
  ninguém deixa o índice para depois.

  | Índice | Consulte antes de | Entra | Sai ou muda |
  | --- | --- | --- | --- |
  | `docs/README.md` (docs, por área) | abrir, procurar ou criar um doc | doc novo: linha na área, motivo no commit | doc apagado, renomeado ou fundido: a linha sai ou muda; doc que o código cita não se apaga |
  | `docs/findings.md` (o que já se sabe) | pesquisar em fork, código, log ou web; abrir um desenho | pesquisa ou medida concluída: uma linha na área (`handoff-template.md` 4.7) | resposta que mudou: a linha é reescrita; resposta que caiu: ganha "**retirada:**" e o motivo, não se apaga |
  | `docs/code-index.md` (código nosso) | criar arquivo, estrutura, teste, harness ou ferramenta | arquivo nosso criado em `src/` ou `tools/` (`code_index.py --skeleton` dá a linha) | arquivo apagado ou renomeado |
  | `docs/logs/INDEX.md` (partidas guardadas) | reler ou pedir uma rodada | gerado por `logs_index.py --check` ao guardar a partida | idem, ao tirar |

  Conferem: `python3 -I tools/docs-check/docs_check.py --check` (docs e índice de docs) e
  `python3 -I tools/code-index/code_index.py --check`, os dois sem `PROBLEM` antes do push.
- **Concluiu, tira, no mesmo commit que conclui.** O histórico é o git e o registro; texto vivo só tem o que está aberto.
  - Handoff: entrega feita, pedido atendido, parecer dado e rodada analisada saem. Handoff não lista o que já foi feito.
  - `docs/plan.md`: item concluído sai da ordem; decisão que deixou de valer sai (vai a "Retirado" só se ainda engana).
  - `docs/inbox/<papel>.md`: um pedido por vez; o planejador o tira ao ler a entrega ou o parecer.
  - `docs/windows-pending.md`: o item validado sai no commit da análise. `docs/backlog.md`: o item que ganha pedido sai.
  - Quadro do doc da área: a linha do item muda de estado; item `encerrado` fica com uma linha e o resto vai ao registro.
- **Sobrescrever, não acrescentar.** Seção nova que substitui outra (desenho fechado sobre rascunho, relato novo sobre o
  anterior, parecer sobre parecer) manda a substituída para o registro **no mesmo commit**:
  `python3 -I tools/docs-check/docs_check.py archive docs/<doc>.md <rótulo>...` move para
  `docs/history/<doc>-record.md` sem mudar texto nem rótulo. No doc ficam, por item: o problema, o desenho fechado, o
  último relato e o último parecer. Rótulo não se renumera: o código e os outros docs o citam, e um rótulo que não está
  no doc está no registro dele.
- **Tetos conferidos** (`tools/docs-check/budgets.tsv`; `docs_check.py --check` antes do push de qualquer commit de
  doc): tamanho por doc e por linha. Doc acima do teto não recebe texto antes de ceder outro ao registro. Um teto só
  desce (`--tighten`, do planejador, ao consolidar).

### Comece aqui

| Doc | Para quê |
| --- | --- |
| `plan.md` | a ordem do trabalho, quem espera o quê, decisões vigentes |
| `findings.md` | o que já foi pesquisado e medido, uma linha por achado: leia antes de pesquisar |
| `code-index.md` | todo arquivo nosso de `src/` e `tools/` e as estruturas herdadas em que nos apoiamos |
| `handoff-planner.md`, `handoff-coder.md`, `handoff-reviewer.md`, `handoff-tester.md` | o que a próxima sessão de cada papel precisa (o testador é o agente que roda as partidas pelo servidor de depuração) |
| `inbox/` | o pedido em aberto de cada papel |
| `windows-pending.md` | o que falta mostrar numa rodada do Windows, por item |
| `backlog.md` | itens abertos sem pedido nem dono |
| `handoff-template.md` | modelos de passagem e o vocabulário de estados |
| `history/validation-log.md` | o que rodou e o que não rodou em cada commit |

### Ativos por área

| Área | Doc | O que mora nele |
| --- | --- | --- |
| Desempenho | `performance-roadmap.md` | o que não muda no desempenho: objetivo (~60 FPS no Ocarina embaixo da sacada), armadilhas, dívidas e regras para não andar em círculo; o estado e o rumo estão no handoff e em `critical-path-study.md` 10 |
| Desempenho | `critical-path-study.md` | **comece por aqui** no desempenho: o programa estrutural para o Ocarina a ~60 FPS (seção 10: fases E0 a E5, o que cada uma move e o que a derruba) e o estudo 3 (seção 9: capturas e hipóteses); os estudos 1 e 2 estão no registro |
| Desempenho | `draw-path-plan.md` | plano vivo da cadeia frente/trás e do draw: PD-2 (`render_thread` E1–E5), `acquire_answer`, `gpu_thread_placement` e `JIT-CLOCK` |
| Desempenho | `perf-ledger.md` | âncoras e saldo do orçamento por jogo (2), método das métricas (0), o que falta medir (4), candidatos de porte (6); o mapa de 2026-11-12 está no registro |
| Desempenho | `unified-memory-plan.md` | memória unificada (UM): ligar a memória do jogo direto como buffer, sem cópia nem rastreio de página |
| Arquitetura | `architecture-plan.md` | contratos (2.2), camadas L0 a L6 (3), proteção antecipada e blocos de refatoração R1 a R7 (12) |
| Medição e diagnóstico | `measurement.md` | roteiro de medida em casa, métricas, ferramentas e a interferência de cada uma |
| Medição e diagnóstico | `debug-server.md` | servidor de depuração: o agente dirige o jogo (entrada por quadro), tira print, lê tempos de quadro e log ao vivo; o porte do Lichii (DS-1) |
| Medição e diagnóstico | `env-switches.md` | todas as variáveis `EDEN_*`, políticas `EDEN_POLICY` (L4) e a linha `[Policy]` |
| Medição e diagnóstico | `settings-audit.md` | auditoria das opções do menu, testes sem build e configuração de referência das rodadas |
| Interface | `plano-ui-temas.md` | proposta de redesenho do frontend Qt e dos temas da biblioteca (outra sessão, 2026-11-18); em revisão |
| Interface | `desenho-tecnico-ui-temas.md` | contrato de implementação dos temas v1, par do plano acima; separado por ser o desenho para o codador |
| Shaders | `native-shader-gaps.md` | tradutor de shaders nativos: famílias tratadas e os itens S |
| GPU: caches e contratos | `gpu-contract-inventory.md` | consumidores, produtores e os achados 7.x (queries, storage nativo, texturas, BC) |
| GPU: caches e contratos | `gpu-produced-data-plan.md` | command lists escritas pela GPU (A3/A4 em 13; consumidor `gpu_written_lists` e `gpu_list_reads` em 15) |
| Vídeo | `video-plan.md` | vídeo do Switch 2: cadeia, AV1, fim de stream, VIC |
| Outros jogos | `game-notes.md` | Mario Tennis, Kirby, StarFox, PRAGMATA, G1–G4, C1 |
| Testes | `test-suite-health.md` | a suíte `tests.exe` e o T1 |

### Referência congelada (mantidos em `docs/` por serem citados em `src/` ou `tools/`)

| Área | Doc | O que guarda (sem novas entregas; histórico extra em `history/*-record.md`) |
| --- | --- | --- |
| Desempenho | `speed-round.md`, `ocarina-walk-design.md`, `back-thread-split-plan.md`, `future-optimizations-plan.md` | rodada V do Ocarina, itens P/D/C, split frente/trás + níveis de estatística, e opções B/C0/C (`parado`) |
| Medição e diagnóstico | `frame-stats-design.md`, `list-diag-design.md` | desenhos fechados do CSV de quadros e do `EDEN_LIST_DIAG` |
| Shaders e políticas | `hmma-design.md`, `l4-policy-design.md` | HMMA compacto (S11) e desenho do registro de políticas L4 |
| GPU e Ocarina | `t4-coherence-fix-plan.md`, `ocarina-plan.md` | escritas seguradas e grão (T4.0–T4.3); bring-up inicial, K1 e áudio do Ocarina |

Estudos encerrados sem citação no código foram consolidados em `history/` (`gpu-command-blocks-record.md`, `implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md`).

### Pastas

| Pasta | O que é |
| --- | --- |
| `roles/` | o fluxo de cada papel (`planner.md`, `reviewer.md`, `coder.md`), lido antes de agir no papel |
| `history/` | registros `<doc>-record.md` (seções movidas, mesmos rótulos), pareceres e relatos antigos, `agents-record.md` (as regras com data e autor) |
| `logs/` | partidas guardadas das rodadas do Windows (`INDEX.md`, `README.md`) |
| `dumps/` | dumps de shader do usuário, um zip só (`README.md`) |
| `reference/` | cópias de outros projetos, só leitura (`README.md`) |
| `config/` | configurações do usuário arquivadas |

Ferramentas: harnesses da nuvem e seus comandos em [tools/README.md](../tools/README.md); Windows em
[tools/windows/README.md](../tools/windows/README.md).

## Inherited from Eden

Kept from upstream and not maintained here: check against the code before relying on them.

Are you just a casual user? Take a look at our [User Handbook](./user) then!

This contains documentation created by developers, build instructions, guidelines, instructions/layouts for [cool stuff we made](./CPMUtil.md), and more.

- **[General Build Instructions](./Build.md)**
- **[CMake Options](./Options.md)**
- **[Cross Compiling](./CrossCompile.md)**
- **[Development Guidelines](./Development.md)**
- **[Dependencies](./Deps.md)**
- **[Debug Guidelines](./Debug.md)**
  - **[RenderDoc](./Debug.md#renderdoc)**
- **[CPM - CMake Package Manager](./CPMUtil.md)**
- **[Platform-Specific Caveats](./Caveats.md)**
- **[The NVIDIA SM86 (Maxwell) GPU](./NvidiaGpu.md)**
- **[Driver Bugs](./DriverBugs.md)**
- **[Building Older Commits](./build/OlderCommits.md)**
- Subsystems:
  - **[Design Overview](./DesignOverview.md)**
  - **[Dynarmic](./dynarmic/README.md)**
  - **[HOS Kernel](./HosKernel.md)**
  - **[Settings](./Settings.md)**

## Policies

Vibeden does not apply Eden's policies. The rules for agents are in [AGENTS.md](../AGENTS.md).

## Externals

Other useful resources in general, take a quick read if you need.

- **[SwitchBrew](https://switchbrew.org/wiki/Main_Page)**
- **[IPS file format](https://zerosoft.zophar.net/ips.php)**
- **[IPSwitch file format](https://github.com/3096/ipswitch)**
- `config/README.md`: configurações do usuário arquivadas (saneadas) e o que está fora do padrão nelas.
