# Vibeden documentation

## Project docs (Portuguese; rules for agents in [AGENTS.md](../AGENTS.md))

Como ler: `AGENTS.md` inteiro, o handoff do seu papel e depois só a linha da tarefa (`AGENTS.md` 9). O **estado atual** de cada
item está no quadro do topo do doc dele, com os estados de `handoff-template.md` 2; abaixo vêm o que vale hoje por assunto e as seções
datadas ainda em uso. O que elas substituíram está em `history/*-record.md`, com os mesmos rótulos. O que falta rodar no Windows fica num lugar só:
`handoff-planner.md` 3.

### Estado e regras

| Doc | O que é | Estado |
| --- | --- | --- |
| `handoff-planner.md`, `handoff-coder.md`, `handoff-reviewer.md` | estado atual de cada papel | vivos |
| `handoff-template.md` | modelos de handoff e de passagem entre papéis; vocabulário fechado de estados | vivo |
| `history/validation-log.md` | uma linha por entrega e por rodada: o que rodou e o que não rodou em cada commit | vivo, só se acrescenta |
| `history/reviewer-2026-11-14.md` | mapa da fila revisada e quatro sondas dirigidas; pareceres nos docs de cada item | registro da revisão sobre `84d19a3` e `tempo` `d6fdafc` |
| `history/reviewer-structure-2026-11-14.md`, `history/reviewer-structure-2026-11-14-files.tsv` | revisão estrutural em 12 grupos e inventário dos 520 caminhos de src/tools | faixa `8c35f3f..9fb206d`, 1.174 commits |
| `dumps/README.md` | dumps de `dump_guest_shaders` que um item em aberto precisa ler (zip, uso interno); como extrair e o que é cada arquivo | vivo |
| `windows-pending.md` | o lote do Windows: o que falta mostrar numa rodada, por item (lugar único; era `handoff-planner.md` 3) | vivo |
| `backlog.md` | itens abertos sem pedido nem dono (era `handoff-planner.md` 6) | vivo |
| `code-index.md` | **índice do código nosso** (todo arquivo de `src/` e `tools/` com a marca do projeto) e dos pontos de entrada do código herdado em que nos apoiamos; conferido por `tools/code-index` | vivo |
| `perf-ledger.md` | **comece aqui para desempenho: o "Mapa de desempenho" do topo é a ordem única do trabalho e diz onde o tempo vai hoje e onde mora cada assunto**; âncoras e saldo do orçamento de desempenho por jogo; auditoria das métricas; o que falta medir; candidatos de porte (6, 7) e o levantamento de API, estruturas e chamadas (8); código desde 10/11 e caminho quente, CQ1 a CQ5 (9) | vivo |
| `logs/README.md` | logs de referência das rodadas do Windows, uma partida por braço, comprimidos; regras do que entra e sai | vivo |
| `env-switches.md` | todas as variáveis `EDEN_*`, o que o log mostra de cada uma, regras da L4 | vivo |
| `architecture-plan.md` | rumo: contratos (2.2), camadas L0 a L6 (3), **ordem vigente (5.0)**, orçamento (12.1) | vivo |

### Itens em andamento

| Doc | O que é | Estado (detalhe no quadro do topo de cada um) |
| --- | --- | --- |
| `ocarina-walk-design.md` | Ocarina andando abaixo da meta: desenho de P-1 (relógio de GPU em nanossegundos), diagnósticos D1 a D3 e pré-desenhos de P-2 a P-5 | P-1 e D1 a D3 `em implementação`; P-3 (S13d) `em desenho` em `native-shader-gaps.md` S13.39 |
| `ocarina-plan.md` | Ocarina: quadro, estado por assunto, evidência da queda do driver, K1 e áudio | O5 `aberto`: queda no driver ao criar um pipeline gráfico |
| `video-plan.md` | doc único do vídeo do Switch 2: cadeia, sintomas V-a a V-h, V1, AV1 (O1e, O1g), fim de stream, VIC-B1 a VIC-B8 | V1 e O1g `aprovado`; fim de stream e VIC `aberto` |
| `native-shader-gaps.md` | tradutor de shaders nativos: famílias já tratadas (consolidado) e os itens vivos S2, S10 a S12 | S10 a S12 `aprovado`; S2 `aberto` |
| `hmma-design.md` | desenho do HMMA compacto (S11) | `aprovado`; falta o A/B |
| `game-notes.md` | outros jogos (Mario Tennis, Kirby, StarFox), G1.1 e C1 | G1.1 e C1 `aprovado` |
| `gpu-contract-inventory.md` | consumidores, produtores e achados 7.1 a 7.9 dos contratos (quadro em 7.0) | 7.5 e janelas do 7.9 `aprovado` (7.9-B4 fechado em 7.9.29); alcance escrito provado com o codador (7.9.26); 7.1 e 7.8 `aberto` |
| `gpu-produced-data-plan.md` | command lists escritas pela GPU; A3/A4 na seção 13 | A3/A4 `aprovado`; consumidor da 4.2 não começou |
| `t4-coherence-fix-plan.md` | escritas seguradas, T4.0 a T4.3 | T4.3 `encerrado`; abertos A, H1-b e o resíduo de storage |

### Referência (itens fechados ou parados)

| Doc | O que é | Estado |
| --- | --- | --- |
| `l4-policy-design.md` | registro de políticas (L4) | onda 1 `encerrado` (5.20); onda 2 sem pedido |
| `list-diag-design.md` | diagnóstico `EDEN_LIST_DIAG` (contrato da sessão na seção 12) | `encerrado`; T3b e T3c não implementados |
| `frame-stats-design.md` | CSV de quadros (FrameStats) | `encerrado` |
| `test-suite-health.md` | suíte `tests.exe` completa e o T1 | T1 `encerrado` (T1.9); G4 `[udp-local]` aberto, baixa |
| `back-thread-split-plan.md` | desempenho da thread de trás no FE: fase 0 e rodadas de medida | `parado`; ver o resumo do topo |
| `future-optimizations-plan.md` | próxima etapa de desempenho: opções B, C0 e C (requisitos, desenho, portões); fontes externas (9) | `parado`; é a leitura do passo 7 de `architecture-plan.md` 5.0 |
| `implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md` | critérios por tipo de trabalho; mecanismos do Lichii para o Ocarina | referência (2026-11-07) |
| `reference/` | biblioteca de consulta: cópias de arquivos de outros projetos, só para leitura (`reference/README.md`) | só consulta; nada é compilado |
| `history/` | registros `*-record.md` (seções movidas dos docs de item, mesmos rótulos), handoffs antigos, pareceres e relatos, docs da era eden-fefw | só consulta |

**Docs citados pelo código** (`grep -rn 'docs/' src tools`): `list-diag-design.md` e `t4-coherence-fix-plan.md` (dezenas de
citações com número de seção), e seções pontuais do inventário, do plano de arquitetura e do plano de command lists. Por isso
esses não foram reorganizados: mover ou renumerar ali quebra a citação (`AGENTS.md` 10).

Ferramentas: Windows (build, deploy, perfis) em [tools/windows/README.md](../tools/windows/README.md); harnesses da nuvem em
`AGENTS.md` 6 e [tools/README.md](../tools/README.md); perfil de CPU do Visual Studio (`.diagsession`) convertido em JSON para
análise em [tools/diagsession-json/README.md](../tools/diagsession-json/README.md).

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
