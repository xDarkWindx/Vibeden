# Handoff: planejador

Atualizado: 2026-11-09 · `dev` em `46d57e9` mais a consolidação dos docs deste commit · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: lote Windows · com o usuário · volta: zip de `logs -Pack` por item da seção 3. As rodadas 1 e 2 (`fc6d5b8`) só
  mostraram que o build compila.
- Próximo passo (2026-11-09, rodada 3): dois achados que bloqueiam o `main`: (1) regressão do FE pelo 7.9 (`gpu-contract-inventory.md`
  7.9.8): **desenho entregue em 7.9.9** (D1: contabilidade de faixa proporcional à atividade; D2: alcance escrito provado no IR; chaves
  de medida que separam leitura de escrita; F6/F7 com o perfil por thread: varredura do `WordManager` 26,6% e `memset` 14,5% da trás,
  D1 item 2 vai primeiro; F8/F9: regressão sem stats de ~20,5 para ~11 FPS, D1 tira até 42,6% da trás, teto ~19 FPS, W medido em
  ~10 vezes mais peças seguradas por quadro), falta a revisão e depois o pedido ao codador; do usuário, sem build: memória do
  processo e de GPU no pai (`c95aa82`, `play`, mesma cena), para comparar com os 5.436 MB do `dd4242c`; (2) o Ocarina no braço P não cai mais (O5 com causa provável) mas trava a
  emulação depois do save (O0.18.3), falta o dump do processo travado · quem: planejador e usuário.
- Depois, em ordem: resto do lote, que não depende do Ocarina; decidir S10-D e S11-D (seção 6); abrir os pedidos VIC-B1 a
  VIC-B8; desenho do fim de stream (`video-plan.md` 3, passo 2), depois da rodada do Bananza no tutorial.
- Bloqueio: nenhum.
- Próximo `main`: quando Ocarina, `tests.exe` e o A/B do 7.5 estiverem validados.

## 2. Leia antes de agir

- `architecture-plan.md` 5.0: a ordem vigente, com o estado de cada passo.
- `ocarina-plan.md`, "Estado por assunto": o que se sabe da queda e o próximo passo.
- `video-plan.md` 2 e 3: quadro e plano do vídeo.
- `gpu-contract-inventory.md` 7.0: estado dos achados 7.1 a 7.9.
- `native-shader-gaps.md`, quadro: S10 a S12, vivos.

## 3. Aguardando validação

Um build do `dev`. Lugar único das pendências de Windows; a linha do `validation-log.md` de cada rodada diz o que ela validou e o
item sai daqui no mesmo commit.

| Item | Falta mostrar | Relato |
| --- | --- | --- |
| Build MSVC e `tests.exe "[native-shader]" "[nx2-audio]" "[native-av1]" "[upload-reorder]"` | compila o que a nuvem não compila; contagens iguais às dos relatos | relato de cada item |
| S3, S5, S6, S9, S12, O1c | sem roteiro próprio: a linha acima e a rodada do Ocarina (boot com áudio, recusas por motivo) | `history/native-shader-gaps-record.md`; `native-shader-gaps.md` S12.4; `ocarina-plan.md` O1c.1 |
| S10, S11 | Ocarina: abertura, título igual, Kokiri Forest sem queda do driver, recusas por motivo; FE, Bananza e Pokopia abrindo | `native-shader-gaps.md` S10.5, S11.1 |
| S11, A/B | `91e8ebc` contra `0456721`, mesma cena e configuração | S11.1 |
| 7.9 | A/B e memória | `gpu-contract-inventory.md` 7.9.6, 7.9.7 |
| O1g | A/B gav1, ffmpeg/Cpu e ffmpeg/Gpu no vídeo do Ocarina e do Bananza; o braço Gpu deve cair em gav1 com o pacote atual | `video-plan.md` O1g.1 |
| Fim de stream (evidência) | Bananza no tutorial com e sem `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`, filtro `Service.AM:Debug` | `video-plan.md` 3 e 4 |
| G1.1 | `tests.exe "[audio-sink]"`; FE e Bananza com áudio normal | `game-notes.md` G1.2 |
| `eb1ebc0`, `964c661` | compila; FE com `EDEN_BACK_THREAD_STATS=1`: linha "Guest CPU writes" sem o campo "held without asking" | `validation-log.md`, 2026-11-09 |
| O1 (K1) | `tests.exe "[k1-kernel]"` (opt-in, pedir pelo nome) compila e passa | `ocarina-plan.md` O1.6 |
| 7.5 | triagem FE e Bananza com `EDEN_QUERY_SEGMENT_VALUES=1` (absolutos CPU e GPU, sem `Query report value not synchronized`); depois A/B FE e Bananza contra `a99d42c` com o diagnóstico desligado, com cena de pouca oclusão e a espera forçada global | `gpu-contract-inventory.md` 7.5.17, 7.5.18 |
| V1, C1 | Mario Tennis e Kirby passam dos ~41 s ou o log nomeia o codec recusado; StarFox passa do `LDSMAX`; FE e Bananza sem mudança | `video-plan.md` V1.3; `game-notes.md` C1.3 |
| A3/A4 | gates de 13.18 e 13.20; A/B FE com `cmd` desligado contra `489357f` | `gpu-produced-data-plan.md` 13 |

## 4. Passagens em aberto

- Para o usuário: lote Windows · `dev` · espera: rodada.
- Para o revisor: desenho 7.9.9 (contrato) · espera: parecer e indicação de modelo/esforço.
- Para o revisor: mecânica do planejador (as duas chaves de experimento em `kObservedNames`, este commit);
  correção de build `2a836bf` (V1.3) e as duas reorganizações de docs de 2026-11-09 (`46d57e9` e este commit,
  só documentos; mudam regras do `AGENTS.md` 10 e o `handoff-template.md`) · espera: parecer no próximo lote.

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Grão segurado de 4 B como padrão (`EDEN_DIRTY_GRAIN=64` volta ao legado); é mitigação, não coerência exata | perda acima de 5% num jogo; perda de bytes a 4 B | `t4-coherence-fix-plan.md`, resumo e 4.1; `history/planner-2026-11.md` 4.1 |
| Custo no Bananza só se afirma com método que resolva 5% em draws/s | — | `history/planner-2026-11.md` 4.1 |
| D1, T4.0 e T4.1 sempre ligados | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | solução genérica | `gpu-produced-data-plan.md`, estado do topo |
| Medir em `Release`, nos dois braços | — | `src/CMakeLists.txt` (`CMAKE_CONFIGURATION_TYPES`) |
| Ordem do trabalho: jogos que param antes do pacote de draw; ensaios de compilação no fim | pedido do usuário; perfil com o limite fora da trás | `architecture-plan.md` 5.0 |
| Binding de ponteiro nativo até o limite do host, sem o teto de 8 MiB; o custo se resolve na contabilidade e no alcance escrito, não com teto | D1 sem recuperar `stage buffers`; braço de escrita a 8 MiB sem ganho; memória fora do orçamento | `gpu-contract-inventory.md` 7.9.2, 7.9.9 |
| HMMA compacto como padrão; inline só sob guarda de predicado | custo na GPU no A/B do S11 | `hmma-design.md`; `native-shader-gaps.md` S11.1 |

## 6. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| O5: queda no driver da NVIDIA ao criar um pipeline gráfico | **alta**; experimento P/G pedido ao codador no `tempo` (O0.18.1), depois rodada do usuário | `ocarina-plan.md`, "Cena 3D e queda do driver", O0.18 |
| VIC-B1 a VIC-B8: defeitos de correção do VIC e da apresentação, preexistentes | **alta** (`AGENTS.md` 2, "crítico continua crítico"); sem pedido; palpite comum no fim da seção | `video-plan.md` 7 |
| Fim de stream e reinício (V-d, V-e, V-f), com desenho; inclui a imagem ociosa do Bananza | média; espera a rodada do Bananza | `video-plan.md` 3 e 4 |
| 7.1, problema A (download antigo sobre escrita pendente); H1-b (`ObtainCPUBuffer` sem marca); resíduo do T4.3 | contrato; sem data | `t4-coherence-fix-plan.md` 2, 11.5.1, 11.5.5 |
| 7.8: mudar o dono do `Composite` | precondição de mexer no dono do scheduler | `gpu-contract-inventory.md` 7.8 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl`; a GPU morre antes do `Host1x` (hipótese) | latente | `frame-stats-design.md` 8.4 |
| S11-D: `Workgroup` na interface do `OpEntryPoint` com SPIR-V 1.3, preexistente | decidir pedido localizado | `native-shader-gaps.md` S11.2 |
| S10-D: anchor `gather-half-order-swapped` com zero ocorrências | decidir pedido mecânico | `native-shader-gaps.md` S10.5, S11.2 |
| Medida integral do SPIR-V de `c2f00` e `dda00` (o zip não traz QMD nem cbuf) | baixa | `native-shader-gaps.md` S11.1 |
| Barreira com cancelamento (`0x942`) e ISBERD de task/mesh | pedem desenho próprio | `native-shader-gaps.md` S12; `ocarina-plan.md` O0.16 |
| S2: `INC`/`DEC` de `RED`/`ATOM` viram leitura no recompilador Maxwell | baixa; pedido pronto | `native-shader-gaps.md` S2.2 |
| Rota NI do puller como rota observada | não implementar pelo rascunho | `gpu-produced-data-plan.md` 13.14, 13.15 |
| Kirby: `nvmap UnpinHandle: Pin count imbalance` | palpite de leitura, sem log | `game-notes.md` G2.1 |
| Observações dos logs do Ocarina sem item (nifm 101, assert de formato 0, e outras) | não analisadas | `ocarina-plan.md`, "Observações dos logs sem item" |
| Leituras de memória não mapeada ("Unmapped Device ReadBlock") no FE e no Bananza | preexistente | zips `...232922`, `...235302` |
| O log descarta o que chega antes de `Log::Initialize` (dica: inicializar antes de construir o `System`, ou um buffer de mensagens precoces despejado na inicialização) | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B; G residual abaixo de 4 B | medição; declarado | `t4-coherence-fix-plan.md` 4.1 |
| Comentários do código citam seções que foram para `history/` (`native-shader-gaps.md` S1, S1.3, S4, S7.1) | mecânica, baixa; o doc aponta o registro | `AGENTS.md` 10 |
| `tools/qmd-harness` sem `run.sh` nem README | mecânica, baixa | `AGENTS.md` 6 |
| G4 `[udp-local]`; `svc_generator.py` fora de sincronia; renome (instalação nova e portátil) | baixa | `test-suite-health.md` T1.7; `ocarina-plan.md` O1.2 |
| Pokopia: carregamento de ~66 s; Bananza com `gpu_accuracy: High` tem travadas | observação | `history/planner-2026-11.md` 4.1 |

## 7. Retirado

| Conclusão | Por que caiu |
| --- | --- |
| "No FE cada binding nativo **escrito** tem 210 a 254 MiB" | o rótulo é a média de todos os bindings; o escrito é ~34 MiB por dispatch e o que cresce é o lido (7.9.9 F1) |
| "A queda do driver no Ocarina vem do compute de 8 MB do HMMA" | com o S11 o compute encolheu e a queda continuou; ela está num pipeline gráfico (O0.17.1) |
| "A metade preta do vídeo do Ocarina vem dos shaders rejeitados ou da reserva do S5" | a causa é o teto de 8 MiB do binding de ponteiro nativo (O0.13.10) |
| "As congeladas do Ocarina vêm das rejeições" | a rejeição já era memoizada e os atrasos começam antes dela |
| "O grão de 4 B custa −6,9% no FE" | não se repetiu em rodadas alternadas |

## 8. Armadilhas desta tarefa

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores; perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1`.
- `vibeden.ps1 tests` usa `TestBuildDir` e `TestFilter` do config; um `vibeden.local.psd1` antigo cai nos padrões.
- A primeira partida de uma build nova compila shaders: compare a segunda. No Ocarina, sem o cache de pipelines em disco a
  abertura demora e a queda vem minutos depois.
- `semtitulo` no nome do CSV de quadros: o jogo foi carregado pelo `main`, sem NACP.
