# Registro de validação

Uma linha por entrega ou rodada no Windows, só acrescentada (`AGENTS.md` 2, "Quando testar"). Serve para voltar atrás:
saber o que rodou em cada commit e, principalmente, o que não rodou. Detalhes ficam na seção citada.

Colunas: data; commit(s); item; quem; o que rodou; o que não rodou e por quê; detalhe.

| Data | Commit(s) | Item | Quem | Rodou | Não rodou (motivo) | Detalhe |
| --- | --- | --- | --- | --- | --- | --- |
| 2026-11-08 | `37ef65a` `33528b6` | 7.7 descritor imutável | codador | FrameStats O2/TSan/ASan+UBSan 45 casos/4390 asserções cada; 7 mutações derrubadas | Vulkan, templates e `back_thread_stats.cpp` (não compilam na nuvem) | `gpu-contract-inventory.md` 7.7.6 |
| 2026-11-08 | `37ef65a`..`3d11fe6` | 7.7 revisão do diff | revisor | FrameStats 3 builds 45/4390; mutantes controle 0/12, 7 derrubadas; sondagem do executor com `throw` (achou B2) | jogo, MSVC (fora da nuvem) | 7.7.7 |
| 2026-11-08 | `03a8162` | 7.7 B2, executor comum | codador | controles do executor 10/10; controle 0/12; 7 mutações; L4 `mutants.sh` 35/35, 182 | produção não mudou: sem jogo | 7.7.10, `history/coder-lot3-validation.md` |
| 2026-11-08 | `3165974` (Main), `2028d03` (Pai: `a625ee8^` + A2.1) | 7.7 Windows | usuário/planejador | build MSVC; `tests.exe [invalidate]` 9/4044; FE Main/Pai/Main; Pokopia Pai/Main/Pai; linhas de log do staging | ramo não coerente (RTX é coerente); Bananza (não passa por caminho diferente); custo da A2.1 desligada (sem A/B próprio) | 7.7.11; zip `vibeden-logs-20261107-232922` |
| 2026-11-08 | `aecc2f0` | marco 7.7: `main` avançado | planejador | — | — | `handoff-planner.md` 3 |
| 2026-11-08 | `16681b8` `54dc270` | 7.8 passo 1, diagnóstico do dono do `Composite` | codador | FrameStats O2/TSan/ASan+UBSan 51 casos/4429 asserções cada; controles do executor 10/10; mutações controle 0/6, 5 derrubadas; mutantes do staging repetidos (runner movido) 0/12 e 7 | `gpu.cpp`, `back_thread_stats.*` (não compilam na nuvem) | 7.8.1, 7.8.2 |
| 2026-11-08 | `738c32d` | 7.8 passo 1 Windows | usuário/planejador | build MSVC; Bananza ~83 s com vídeo nativo; FE ~91 s andando; `Composite off-owner: 0` | Pokopia (não pedido); A/B (custo declarado fora do caminho de draw); divergência não ocorreu, então a ligação do aviso no `gpu.cpp` não foi exercitada | 7.8.3; zip `vibeden-logs-20261107-235302` |
| 2026-11-08 | `4eb543a` `27b11a5` | S1: `RED` (0x98e) com tipo U32/S32/F32.ADD | codador | `native-shader-harness/run.sh` 3 casos/59 asserções (contra o cabeçalho antigo: 2 falham); controles do executor 10/10; mutantes controle 0/3, 5 derrubadas (2/1/1/1/1) | `tests.exe` (arquivo `native_shader.cpp` inteiro, MSVC); FE na cena dos ~70 s; sem A/B (fora do caminho quente); spec SM89 e NAK, não medido no Ampere SM87 | `native-shader-gaps.md` S1.1 |
| 2026-11-08 | `16681b8` `54dc270` `ebbc726` (árvore `738c32d`) | 7.8 revisão localizada: aprovado, sem [B], deixas D1–D4 | revisor | leitura do diff/pedido/7.8.2, ligação e shutdown; comparação AST da tabela e exercise do staging; classificador comum intacto; diff check | não repetidos harnesses/mutantes/sanitizers relatados (sem suspeita concreta, AGENTS 2); sem MSVC/jogo/A/B; gpu.cpp só lido. Custo: RecordOwner também pode rodar por draw; qualifica a justificativa de A/B da linha Windows anterior, a considerar na próxima medição conjunta | `gpu-contract-inventory.md` 7.8.4; Windows já registrado em 7.8.3, zip não reanalisado |
