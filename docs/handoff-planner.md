# Handoff do planejador

Estado atual e ponteiros. O histórico está em `docs/history/planner-2026-11.md`; o handoff completo até `dfd0c53`, com as
rodadas de 2026-11-07 a 2026-11-09, está na última seção dele. Consulte só quando uma dúvida concreta pedir.

## 0. Cabeçalho

- Papel: planejador. Atualizado em 2026-11-09 sobre `aa54ca0` do `dev`, mais a reorganização dos docs do mesmo dia (quadros de
  estado no topo dos docs de item, `docs/README.md` por área; convenção em `AGENTS.md` 10).
- `main` em `8c35f3f` (marco do T1, 2026-11-08). O `dev` está mais de 200 commits à frente, sem marco vencido desde então.
  Critério para o próximo avanço do `main`: Ocarina, `tests.exe` e o A/B do 7.5 validados no lote Windows.

## 1. Estado em três linhas

- **Pronto:** tudo o que está no lote Windows (seção 3) está aprovado no diff; a fila do revisor está vazia (seção 4).
- **Em curso:** lote Windows. As rodadas 1 e 2 (`fc6d5b8`) só mostraram que o build compila: o Ocarina cai dentro do driver da
  NVIDIA ao criar um **pipeline gráfico** durante a carga do cache de pipelines (`ocarina-plan.md` O0.17 e O0.17.1). Nenhum outro
  item do roteiro rodou ainda.
- **Próximo:** (1) identificar o pipeline da queda pelo dump (`key.unique_hashes`) e obter o SPIR-V dos programas dele; (2) o
  resto do lote, que não depende do Ocarina (`tests.exe`, FE, Bananza, Mario Tennis, Kirby, StarFox, A/B do 7.5); (3) decidir os
  [D] do S11.2 (seção 6); (4) desenho do fim de vídeo e reinício (V-d, V-e, V-f de `video-plan.md`) depois da rodada do Bananza
  no tutorial.

## 2. Leia antes de agir

`AGENTS.md`; este arquivo; depois só a área (o quadro de estado no topo de cada doc diz as seções de cada item):
- shaders nativos: `native-shader-gaps.md` S10.5 a S12 e `hmma-design.md`;
- Ocarina: `ocarina-plan.md`, quadro do topo e O0.14 a O0.17.1;
- vídeo do Switch 2: `video-plan.md`;
- outros jogos: `game-notes.md`;
- binding de ponteiro nativo: `gpu-contract-inventory.md` 7.9.2 a 7.9.7; oclusão: 7.5.15 a 7.5.18 (quadro em 7.0).

## 3. Lote Windows pendente

Um build do `dev`; por item, o que a rodada precisa mostrar. A linha do `validation-log.md` de cada rodada diz quais itens ela
validou, para esta lista encolher. **Esta tabela é o único lugar das pendências de Windows**; os outros docs apontam para cá.
Rodadas 1 e 2 (`fc6d5b8`, zips `vibeden-logs-20261109-171005` e `-171346`): compila e inicia; nenhum item abaixo validado.

| Item | O que mostrar | Onde |
| --- | --- | --- |
| Build MSVC e `tests.exe "[native-shader]" "[nx2-audio]" "[native-av1]" "[upload-reorder]"` | compila o que a nuvem não compila; contagens batem com os relatos | relatos dos itens |
| S10 e S11 | Ocarina: abertura, título igual, Kokiri Forest sem queda do driver, recusas por motivo; FE, Bananza e Pokopia abrindo | S10.5, S11.1 |
| S3, S5, S6, S9, S12, O1c | sem roteiro próprio: contam com a primeira linha (`tests.exe`) e com a rodada do Ocarina (boot com áudio, recusas por motivo); o que cada um espera está no fim do relato dele | quadros de `native-shader-gaps.md` e `ocarina-plan.md` |
| A/B do S11 | `91e8ebc` contra `0456721`, mesma cena e configuração | S11.1 |
| 7.9 | A/B e memória | 7.9.6, 7.9.7 |
| O1g | A/B gav1, ffmpeg/Cpu, ffmpeg/Gpu no vídeo do Ocarina e do Bananza; o braço Gpu deve cair em gav1 com o pacote atual | O1g.1 |
| EOS | Bananza no tutorial com e sem `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`, `Service.AM:Debug` | `video-plan.md` |
| G1.1 | `tests.exe "[audio-sink]"`; FE e Bananza com áudio normal (o jogo já passou da queda na rodada 4) | `game-notes.md` G1.2 |
| `eb1ebc0`, `964c661` | compila; FE com `EDEN_BACK_THREAD_STATS=1`: a linha "Guest CPU writes" sem o campo "held without asking" | `validation-log.md` 2026-11-09 |
| O1.5 | `tests.exe "[k1-kernel]"` (opt-in, pedir explicitamente) compila e passa | `ocarina-plan.md` O1.6 |
| 7.5 | triagem FE e Bananza com `EDEN_QUERY_SEGMENT_VALUES=1` (absolutos CPU/GPU, sem `Query report value not synchronized`); depois A/B FE e Bananza contra `a99d42c` com o diagnóstico desligado, incluindo cena com pouca oclusão e a espera forçada global | `gpu-contract-inventory.md` 7.5.18 |
| V1, C1 | Mario Tennis e Kirby passam dos ~41 s ou o log nomeia o codec recusado; StarFox passa do `LDSMAX`; FE e Bananza sem mudança | `game-notes.md` V1.3, C1.3 |
| K1, A3/A4 | gates de O1.3/O1.4 e 13.18/13.20; A/B FE com `cmd` desligado contra `489357f` | `ocarina-plan.md`, `gpu-produced-data-plan.md` |

## 4. Fila do revisor

Vazia. Últimos pareceres (todos sem [B] aberto; ponteiros em `handoff-reviewer.md` 2): 7.5 (7.5.18), V1 (V1.2 e delta V1.4),
C1 (C1.4), S12-B1 (S12.5), MSVC-B1, S6 (S6.2), O1.5 (O1.7) e o lote mecânico `b7453ec`/`eb1ebc0`/`964c661`
(`history/reviewer-2026-11.md`, fim). Sem revisão ainda: a correção de build `2a836bf` (V1.3), que entra no próximo lote
mecânico, e a reorganização dos docs de 2026-11-09 (só documentos).

## 5. Decisões vigentes

| Decisão | Evidência | O que a derrubaria | Fonte |
| --- | --- | --- | --- |
| Grão segurado de 4 B como padrão; 64 B por `EDEN_DIRTY_GRAIN=64` | FE −0,3% em draws/s; tempo da trás por draw: FE +0,2%, Bananza +1,6%, Pokopia +1,1%; FPS igual; `blkcmp` a 4 B sem faixa em risco | perda acima de 5% num jogo; perda de bytes a 4 B | `history/planner-2026-11.md` 4.1 |
| O 4 B é mitigação, não coerência exata | G abaixo de 4 B ou desalinhado continua | — | `t4-coherence-fix-plan.md` 4.1 |
| Custo no Bananza só se afirma com método que resolva 5% em draws/s | variação de 4,7% a 15,7% entre rodadas iguais | o tempo por draw já resolve a trás; falta o custo do escritor | idem |
| D1, T4.0, T4.1 sempre ligados | correções de bug e UB; harness; A/B | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | solução genérica | `history/planner-2026-11.md`, Anexo A 7.4 |
| Medir em `Release`, nos dois braços | `RelWithDebInfo` fica fora das opções do projeto (`CMAKE_CONFIGURATION_TYPES` só tem `Debug` e `Release`) e usa outro `sirit` | — | `src/CMakeLists.txt`, bloco do MSVC |
| Rumo depois da L4: base por caminho, A3/A4 num consumidor real, pacote de draw na mesma thread antes de concorrência | revisão `637f0d8`, decisão do usuário | perfil novo com o limite fora da trás | `architecture-plan.md` 5.2 |
| Binding de ponteiro nativo até o limite do host, sem o teto de 8 MiB | a faixa preta do Ocarina some com 32 MiB (O0.13.10) | A/B ou memória fora do orçamento | `gpu-contract-inventory.md` 7.9.2 |
| HMMA compacto (uma função por programa) como padrão; inline só sob guarda de predicado | 372 HMMA: 8.325.652 → 57.936 B, bits iguais à expansão (S11.1); aprovado (S11.2) | custo na GPU no A/B do S11; queda do driver persistir | `hmma-design.md`, S11.1 |
| Ensaios de compilação (B1: LTO, AVX2, PGO) no fim do projeto | decisão do usuário, 2026-11-09 | pedido do usuário | `architecture-plan.md` 5.2.2 |
| Jogos que param antes do pacote de draw (V1, C1, VIC, Kirby nvmap, Ocarina) | decisão do usuário, 2026-11-09: suíte maior e generalização descoberta antes | pedido do usuário | `architecture-plan.md` 5.2.2 |
| Fluxo, revisão e testes | decisões do usuário de 2026-11-08 e 2026-11-09 | — | `AGENTS.md` 2 |

**Fatos medidos que orientam o trabalho:** o FE é limitado pela thread de trás, não pela GPU (5700X/RTX: 10,85 µs por draw,
20,5 FPS; 5800X3D/RX 9070 XT: 10,36 µs, 21,5 FPS; trás ~83% ocupada nos dois). O quadro custa
`draws por quadro × tempo por draw ÷ busy`. O `semtitulo` no CSV vem de carregar pelo `main`, sem NACP (`core.cpp`, falha do
`ReadTitle` em `System::Impl::Load`).

## 6. Aberto

| Item | Prioridade e estado | Fonte |
| --- | --- | --- |
| **Ocarina: queda no driver da NVIDIA criando um pipeline gráfico** na carga do cache (mesmo deslocamento de O0.14.1 e O0.15.2); suspeitos: IPA centroid `6b10273`, SGXT, bindings do 7.9 (hipóteses) | **prioridade**; identificar o pipeline pelo dump e obter o SPIR-V | `ocarina-plan.md` O0.17.1 |
| `tests.exe "[k1-kernel]"` nunca rodou (o teste só passou a compilar em `b30b187`) | lote Windows, opt-in | `ocarina-plan.md` O1.6, O1.7 |
| [D] do S11.2: `Workgroup` listado na interface do `OpEntryPoint` com SPIR-V 1.3 (`spirv_emit_context.cpp:654`), preexistente | decidir pedido localizado | S11.2 |
| [D] do S11.2: anchor `gather-half-order-swapped` com zero ocorrências; o runner S10 completo não reproduz | decidir pedido mecânico | S10.5, S11.2 |
| Medida integral do SPIR-V de `c2f00`/`dda00` | pendente: o zip não traz QMD/cbuf | S11.1 |
| Barreira com cancelamento (`0x942`) e ISBERD de task/mesh | fora do S12: pedem desenho próprio | S12 |
| `Composite` fora da thread dona: incrementos de syncpoint fora da GPU (`native_video_decoder.cpp`, `cdma_pusher.cpp`); pool e scheduler sem trava | hipótese com aviso sempre ligado (0 ocorrências no FE e no Bananza, 7.8.3); precondição de qualquer mudança no dono do scheduler | `gpu-contract-inventory.md` 7.8 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl`; a GPU é destruída antes do `Host1x` | latente, hipótese | `frame-stats-design.md` 8.4 |
| 7.5: contador de oclusão zerado a cada submissão | aprovado (7.5.18); Windows: build, `tests.exe`, triagem com `EDEN_QUERY_SEGMENT_VALUES=1`, A/B FE e Bananza contra `a99d42c` | `gpu-contract-inventory.md` 7.5.15 |
| A: download antigo sobre escrita pendente; H1-b: `ObtainCPUBuffer` sem marca; resíduo do T4.3 | contrato, proposta T4.3b, hipótese | `t4-coherence-fix-plan.md` 2, 11.5.1, 11.5.5 |
| Rota NI do puller | esperar fechamento atualizado de 13.14; não implementar pelo rascunho | `gpu-produced-data-plan.md` 13.14 |
| S2: `INC`/`DEC` de `RED`/`ATOM` viram leitura no recompilador Maxwell | baixa; pronto para pedido localizado | S2.1 |
| Bananza: imagem ociosa devolvida ~41 mil vezes/s depois do vídeo (`native_video_decoder.cpp`, contador `idle_releases`) | desempenho; entra no desenho V-d/V-e/V-f | `video-plan.md` |
| Leituras de memória não mapeada (`device_memory_manager.inc`, "Unmapped Device ReadBlock") no FE e no Bananza | preexistente; investigar depois | zips `...232922`, `...235302` |
| O log descarta o que chega antes de `Log::Initialize` (`logging.cpp`, `FmtLogMessageImpl` sem `logging_instance`) | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B; G residual abaixo de 4 B | medição; declarado | `t4-coherence-fix-plan.md` 4.1 |
| G4 `[udp-local]`; `svc_generator.py` fora de sincronia; renome (instalação nova e portátil) | baixa | `test-suite-health.md` T1.7, `ocarina-plan.md` O1.2 |
| Kirby: `nvmap UnpinHandle: Pin count imbalance` (rodada 1, 0,1 FPS) | não analisado | `game-notes.md` G2 |
| `EDEN_NX2_AV1_DECODER` e `EDEN_QUERY_SEGMENT_VALUES` não estão em `kObservedNames`: a linha `[Policy] observed` não as mostra (cada uma loga a própria configuração só quando o caminho roda) | mecânica, baixa; decidir se entram na lista antes dos A/B do O1g e do 7.5 | `env-switches.md`, topo; `core/policy_registry.h` |
| `tools/qmd-harness` sem `run.sh` nem README (só `mutants.sh`) | mecânica, baixa | `AGENTS.md` 6 |
| Seções com numeração repetida (`native-shader-gaps.md` S1.5 e S4.2, duas de cada) | marcadas "(segunda)" no título; não renumeradas para não quebrar citações | — |
| Pokopia: carregamento de ~66 s; `gpu_accuracy: High` no Bananza com travadas | observação | `history/planner-2026-11.md` 4.1 |

## 7. Retirado (recente; o resto no histórico)

| Conclusão | Por que caiu |
| --- | --- |
| "A metade preta do vídeo do Ocarina vem dos shaders rejeitados ou da reserva do S5" | a causa é o teto de 8 MiB do binding de ponteiro nativo (O0.13.10) |
| "As congeladas do Ocarina vêm das rejeições" (S4) | a rejeição já era memoizada (S4.1) |
| "O grão de 4 B custa −6,9% no FE" | não se repetiu em rodadas alternadas (−0,3%) |
| "O `PerfStats` não é alimentado no FE" | o compositor chama `EndSystemFrame` (`nvdisp_disp0.cpp:104`) |

## 8. Armadilhas

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores (`E:\GitRepos\vibeden-tools`); perfis novos do exemplo não chegam sozinhos
  ao `vibeden.local.psd1` do usuário.
- `vibeden.ps1 tests` usa `TestBuildDir`/`TestFilter` do config; um `vibeden.local.psd1` antigo cai nos padrões.
- A primeira partida de uma build nova compila shaders: compare a segunda. No Ocarina, sem o cache de pipelines em disco a
  abertura demora e a queda vem minutos depois (O0.15.2).

## 9. Como verificar

`AGENTS.md` 6. Contagens esperadas: as do relato de cada item.
