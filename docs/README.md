# Vibeden documentation

## Project docs (Portuguese; rules for agents in [AGENTS.md](../AGENTS.md))

| Doc | O que é | Estado |
| --- | --- | --- |
| `handoff-planner.md`, `handoff-coder.md`, `handoff-reviewer.md` | estado atual de cada papel (modelo em `handoff-template.md`) | vivos |
| `architecture-plan.md` | rumo: contratos, camadas L0-L6, ordem (5.1), orçamento (12.1) | vivo |
| `gpu-contract-inventory.md` | consumidores, produtores e defeitos abertos dos contratos (7.x) | referência |
| `t4-coherence-fix-plan.md` | escritas seguradas, T4.0-T4.3 | T4.3 fechado; H1-b e A abertos |
| `l4-policy-design.md` | registro de políticas (L4) | onda 1 em validação |
| `list-diag-design.md` | diagnóstico `EDEN_LIST_DIAG` | pronto; referência |
| `frame-stats-design.md` | CSV de quadros | pronto; referência |
| `gpu-produced-data-plan.md` | command lists escritas pela GPU | plano; passos 2-6 da arquitetura |
| `back-thread-split-plan.md`, `back-thread-phase3-design.md` | desempenho da thread de trás (FE) | rodadas e opções; ver o resumo do topo |
| `future-optimizations-plan.md` | requisitos de B, sets por banco, bindless; fontes externas (9) | referência |
| `implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md` | critérios por tipo de trabalho; Ocarina | referência |
| `model-selection.md` | modelo e esforço para implementar um desenho revisto | vivo |
| `env-switches.md` | todas as variáveis `EDEN_*` | vivo |
| `history/` | handoffs antigos, mutações por item, docs da era eden-fefw | só consulta |

Windows build, deploy and profiles: [tools/windows/README.md](../tools/windows/README.md).

## Inherited from Eden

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
