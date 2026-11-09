# Handoff do planejador

Estado atual e ponteiros. O histórico está em `docs/history/planner-2026-11.md`; o handoff completo até `dfd0c53`, com as
rodadas de 2026-11-07 a 2026-11-09, está na última seção dele. Consulte só quando uma dúvida concreta pedir.

## 0. Cabeçalho

- Papel: planejador. Escrito em 2026-11-09 sobre `dfd0c53` do `dev`, no enxugamento dos handoffs (`AGENTS.md` 10).
- `main` em `8c35f3f` (marco do T1, 2026-11-08). O `dev` está mais de 200 commits à frente, sem marco vencido desde então.

## 1. Estado em três linhas

- **Pronto, aprovado no diff e esperando Windows:** S3/S4/S5, S9 famílias 1–3, S10 (S10.1 a S10.6), S11 (HMMA compacto, S11.2),
  7.9.2/7.9.3 com C1/C2 (7.9.7), O1c, O1g, K1, A3/A4, G1.1. Lista do que cada um precisa mostrar na seção 3.
- **Em curso:** nada com codador. Prontos sem dono: V1 e C1 (`game-notes.md`), S12 (`native-shader-gaps.md`). O C1 tem desenho
  curto e passa pelo revisor antes do prompt (`AGENTS.md` 2).
- **Próximo:** corrigir o teste K1 que não compila (seção 6, primeira linha); lote Windows (seção 3); fila do revisor (seção 4); decidir os [D] do S11.2 (seção 6); desenho do fim de vídeo e
  reinício (V-d, V-e, V-f de `video-plan.md`) depois da rodada do Bananza no tutorial.

## 2. Leia antes de agir

`AGENTS.md`; este arquivo; depois só a área:
- shaders nativos: `native-shader-gaps.md` S10.5 a S12 e `hmma-design.md`;
- Ocarina: `ocarina-plan.md` O0.13.10 a O0.16;
- vídeo do Switch 2: `video-plan.md`;
- outros jogos: `game-notes.md`;
- binding de ponteiro nativo: `gpu-contract-inventory.md` 7.9.2 a 7.9.7; oclusão: 7.5.10 e 7.5.11.

## 3. Lote Windows pendente

Um build do `dev`; por item, o que a rodada precisa mostrar. A linha do `validation-log.md` de cada rodada diz quais itens ela
validou, para esta lista encolher.

| Item | O que mostrar | Onde |
| --- | --- | --- |
| Build MSVC e `tests.exe "[native-shader]" "[nx2-audio]" "[native-av1]" "[upload-reorder]"` | compila o que a nuvem não compila; contagens batem com os relatos | relatos dos itens |
| S10 e S11 | Ocarina: abertura, título igual, Kokiri Forest sem queda do driver, recusas por motivo; FE, Bananza e Pokopia abrindo | S10.5, S11.1 |
| A/B do S11 | `91e8ebc` contra `0456721`, mesma cena e configuração | S11.1 |
| 7.9 | A/B e memória | 7.9.6, 7.9.7 |
| O1g | A/B gav1, ffmpeg/Cpu, ffmpeg/Gpu no vídeo do Ocarina e do Bananza; o braço Gpu deve cair em gav1 com o pacote atual | O1g.1 |
| EOS | Bananza no tutorial com e sem `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`, `Service.AM:Debug` | `video-plan.md` |
| G1.1 | `tests.exe "[audio-sink]"`; FE e Bananza com áudio normal (o jogo já passou da queda na rodada 4) | `game-notes.md` G1.2 |
| K1, A3/A4 | gates de O1.3/O1.4 e 13.18/13.20; A/B FE com `cmd` desligado contra `489357f` | `ocarina-plan.md`, `gpu-produced-data-plan.md` |

## 4. Fila do revisor

1. `bffb524` (S6, relato S6.1): sem parecer próprio.
2. `b7453ec` (mecânica do planejador: estreitamento para o MSVC): sem revisão de lote.
3. Delta 7.5.11 (resposta aos [B] de 7.5.10), antes de o 7.5.7 + 7.5.9 ir ao codador B.
4. S7-B1: resposta em `ocarina-plan.md` O0.13.11 (grau do S7.1 corrigido).

O O1h (`94c92ed`, `96185b7`) não entra na fila: ver seção 6.

## 5. Decisões vigentes

| Decisão | Evidência | O que a derrubaria | Fonte |
| --- | --- | --- | --- |
| Grão segurado de 4 B como padrão; 64 B por `EDEN_DIRTY_GRAIN=64` | FE −0,3% em draws/s; tempo da trás por draw: FE +0,2%, Bananza +1,6%, Pokopia +1,1%; FPS igual; `blkcmp` a 4 B sem faixa em risco | perda acima de 5% num jogo; perda de bytes a 4 B | `history/planner-2026-11.md` 4.1 |
| O 4 B é mitigação, não coerência exata | G abaixo de 4 B ou desalinhado continua | — | `t4-coherence-fix-plan.md` 4.1 |
| Custo no Bananza só se afirma com método que resolva 5% em draws/s | variação de 4,7% a 15,7% entre rodadas iguais | o tempo por draw já resolve a trás; falta o custo do escritor | idem |
| D1, T4.0, T4.1 sempre ligados | correções de bug e UB; harness; A/B | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | solução genérica | `history/planner-2026-11.md`, Anexo A 7.4 |
| Medir em `Release`, nos dois braços | `RelWithDebInfo` fica fora das opções do projeto e usa outro `sirit` | — | `src/CMakeLists.txt:139-148` |
| Rumo depois da L4: base por caminho, A3/A4 num consumidor real, pacote de draw na mesma thread antes de concorrência | revisão `637f0d8`, decisão do usuário | perfil novo com o limite fora da trás | `architecture-plan.md` 5.2 |
| Binding de ponteiro nativo até o limite do host, sem o teto de 8 MiB | a faixa preta do Ocarina some com 32 MiB (O0.13.10) | A/B ou memória fora do orçamento | `gpu-contract-inventory.md` 7.9.2 |
| HMMA compacto (uma função por programa) como padrão; inline só sob guarda de predicado | 372 HMMA: 8.325.652 → 57.936 B, bits iguais à expansão (S11.1); aprovado (S11.2) | custo na GPU no A/B do S11; queda do driver persistir | `hmma-design.md`, S11.1 |
| Fluxo, revisão e testes | decisões do usuário de 2026-11-08 e 2026-11-09 | — | `AGENTS.md` 2 |

**Fatos medidos que orientam o trabalho:** o FE é limitado pela thread de trás, não pela GPU (5700X/RTX: 10,85 µs por draw,
20,5 FPS; 5800X3D/RX 9070 XT: 10,36 µs, 21,5 FPS; trás ~83% ocupada nos dois). O quadro custa
`draws por quadro × tempo por draw ÷ busy`. O `semtitulo` no CSV vem de carregar pelo `main`, sem NACP (`core.cpp:366`).

## 6. Aberto

| Item | Prioridade e estado | Fonte |
| --- | --- | --- |
| **`src/tests/core/address_arbiter_kernel.cpp:38` e `:92` não compilam:** `table.entries[1].Store(...)` chama um método não const pelo `operator[]` const do `SparseLargeVector` (`sparse_large_vector.h:155`). Achado pelo `tools/msvc-check` (verificado por leitura); o arquivo (`029ca23`, K1) nunca passou pelo MSVC | **alta:** o `tests.exe` do próximo lote quebra aqui. Pedido localizado ao codador antes do lote, com o teste K1 rodando depois da correção | `validation-log.md` 2026-11-09, msvc-check |
| **O1h:** `EDEN_NATIVE_SKIP_HASH` tinha destino "apagar quando o S7 fechar", e o S7 fechou quanto à causa (teto de 8 MiB) | remoção mecânica no próximo lote; não vale revisar o O1h, só a remoção. O S11.1 cita a chave só para mandar deixá-la ausente | `env-switches.md`, O0.13.10 |
| [D] do S11.2: `Workgroup` listado na interface do `OpEntryPoint` com SPIR-V 1.3 (`spirv_emit_context.cpp:654`), preexistente | decidir pedido localizado | S11.2 |
| [D] do S11.2: anchor `gather-half-order-swapped` com zero ocorrências; o runner S10 completo não reproduz | decidir pedido mecânico | S10.5, S11.2 |
| Medida integral do SPIR-V de `c2f00`/`dda00` | pendente: o zip não traz QMD/cbuf | S11.1 |
| Barreira com cancelamento (`0x942`) e ISBERD de task/mesh | fora do S12: pedem desenho próprio | S12 |
| Validações Windows de 2026-11-09 sem linha no `validation-log.md` | registradas como retroativas no commit deste enxugamento | `validation-log.md` |
| `Composite` fora da thread que grava (`native_video_decoder.cpp:129`, `cdma_pusher.cpp:111`); pool e scheduler sem trava | hipótese com aviso sempre ligado; precondição de qualquer mudança no dono do scheduler | `gpu-contract-inventory.md` 7.8 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl`; a GPU é destruída antes do `Host1x` | latente, hipótese | `frame-stats-design.md` 8.4 |
| 7.5: contador de oclusão zerado a cada submissão | adiado (7.5.4); delta 7.5.11 na fila do revisor | `gpu-contract-inventory.md` 7.5.3–7.5.11 |
| A: download antigo sobre escrita pendente; H1-b: `ObtainCPUBuffer` sem marca; resíduo do T4.3 | contrato, proposta T4.3b, hipótese | `t4-coherence-fix-plan.md` 2, 11.5.1, 11.5.5 |
| Rota NI do puller | esperar fechamento atualizado de 13.14; não implementar pelo rascunho | `gpu-produced-data-plan.md` 13.14 |
| S2: `INC`/`DEC` de `RED`/`ATOM` viram leitura no recompilador Maxwell | baixa; pronto para pedido localizado | S2.1 |
| Bananza: imagem ociosa devolvida ~41 mil vezes/s depois do vídeo (`native_video_decoder.cpp:728-741`) | desempenho; entra no desenho V-d/V-e/V-f | `video-plan.md` |
| Leituras de memória não mapeada (`device_memory_manager.inc:514`) no FE e no Bananza | preexistente; investigar depois | zips `...232922`, `...235302` |
| O log descarta o que chega antes de `Log::Initialize` (`logging.cpp:427`) | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B; G residual abaixo de 4 B | medição; declarado | `t4-coherence-fix-plan.md` 4.1 |
| `EDEN_CPU_WRITE_PAGES` ainda no código, rejeitado | remoção mecânica | `l4-policy-design.md` |
| G4 `[udp-local]`; `svc_generator.py` fora de sincronia; renome (instalação nova e portátil) | baixa | `test-suite-health.md` T1.7, `ocarina-plan.md` O1.2 |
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
- O clone da sessão pode vir raso: `git fetch --unshallow origin dev` antes de procurar um SHA.

## 9. Como verificar

`AGENTS.md` 6. Contagens esperadas: as do relato de cada item.
