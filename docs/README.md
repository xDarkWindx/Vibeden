# Vibeden documentation

## Project docs (Portuguese; rules for agents in [AGENTS.md](../AGENTS.md))

Como ler: `AGENTS.md` inteiro, o handoff do seu papel e depois só a linha da tarefa (`AGENTS.md` 9). O **estado atual** de cada
item está no quadro do topo do doc dele ("Estado por item", "Ordem e estado", "Resumo normativo"); as seções abaixo do quadro são
o registro datado (pedido, relato, parecer) e não se reescrevem. O que falta rodar no Windows fica num lugar só:
`handoff-planner.md` 3.

### Estado e regras

| Doc | O que é | Estado |
| --- | --- | --- |
| `handoff-planner.md`, `handoff-coder.md`, `handoff-reviewer.md` | estado atual de cada papel (modelo em `handoff-template.md`) | vivos |
| `history/validation-log.md` | uma linha por entrega e por rodada: o que rodou e o que não rodou em cada commit | vivo, só se acrescenta |
| `env-switches.md` | todas as variáveis `EDEN_*`, o que o log mostra de cada uma, regras da L4 | vivo |
| `architecture-plan.md` | rumo: contratos (2.2), camadas L0 a L6 (3), ordem vigente (5.2.2), orçamento (12.1) | vivo |

### Itens em andamento

| Doc | O que é | Estado (detalhe no topo de cada um) |
| --- | --- | --- |
| `ocarina-plan.md` | Ocarina: rodadas de evidência (O0.x) e itens O1 a O4 | em curso: queda no driver ao criar um pipeline gráfico (O0.17.1) |
| `native-shader-gaps.md` | lacunas do tradutor de shaders nativos, S1 a S12 | S3 a S12 aprovados à espera do Windows; S2 aberto |
| `hmma-design.md` | desenho do HMMA compacto (S11) | implementado e aprovado; falta o A/B |
| `game-notes.md` | outros jogos (Mario Tennis, Kirby, StarFox) e os itens V1 e C1 | V1 e C1 aprovados à espera do Windows |
| `video-plan.md` | vídeo do Switch 2: inventário V-a a V-h e plano | desenho do fim de stream (V-d, V-e, V-f) por fazer |
| `gpu-contract-inventory.md` | consumidores, produtores e achados 7.1 a 7.9 dos contratos (quadro em 7.0) | 7.5 e 7.9 à espera do Windows; 7.1 e 7.8 abertos |
| `gpu-produced-data-plan.md` | command lists escritas pela GPU; A3/A4 em 13.x | A3/A4 aprovados à espera do Windows; rota NI esperando o fechamento de 13.14 |
| `t4-coherence-fix-plan.md` | escritas seguradas, T4.0 a T4.3 | T4.3 fechado; abertos A, H1-b e o resíduo de storage |

### Referência (itens fechados ou parados)

| Doc | O que é | Estado |
| --- | --- | --- |
| `l4-policy-design.md` | registro de políticas (L4) | onda 1 com marco vencido (5.20); onda 2 sem pedido |
| `list-diag-design.md` | diagnóstico `EDEN_LIST_DIAG` (contrato da sessão na seção 12) | pronto; T3b e T3c não implementados |
| `frame-stats-design.md` | CSV de quadros (FrameStats) | pronto |
| `test-suite-health.md` | suíte `tests.exe` completa e o T1 | T1 fechado (T1.9); G4 `[udp-local]` aberto, baixa |
| `back-thread-split-plan.md`, `back-thread-phase3-design.md` | desempenho da thread de trás no FE: rodadas e opções B, C, C0 | parado; ver o resumo do topo antes de retomar |
| `future-optimizations-plan.md` | requisitos do pacote de draw, sets por banco e bindless; fontes externas (9) | referência para o item 4 de `architecture-plan.md` 5.2.2 |
| `implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md` | critérios por tipo de trabalho; mecanismos do Lichii para o Ocarina | referência (2026-11-07) |
| `history/` | handoffs antigos, pareceres e relatos por item, a recomendação de modelo retirada, docs da era eden-fefw | só consulta |

Ferramentas: Windows (build, deploy, perfis) em [tools/windows/README.md](../tools/windows/README.md); harnesses da nuvem em
`AGENTS.md` 6 e [tools/README.md](../tools/README.md).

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
