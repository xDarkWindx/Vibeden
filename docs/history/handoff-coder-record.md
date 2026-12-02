# Registro de `handoff-coder.md`

O handoff do codador como estava, sem mudar o texto. Só consulta.

<!-- moved from docs/handoff-coder.md on 2026-11-14: the whole handoff, a list of past deliveries -->

# Handoff do codador até 2026-11-14 (texto como estava)

Atualizado: 2026-11-14 (V1, V2.1, V3, V4, V8.3, V9, V10.3 e o passo 1 de V7 da rodada de velocidade entregues na branch `speed`; blocos de refatoração R1 a R5 e R7 de `architecture-plan.md` 12.6 entregues antes) · `dev` no commit deste handoff (último código: `b7ef48d6`; última ferramenta: `047d9535`) · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: nenhum. Logs-B1 (formato) e Logs-B3 entregues no branch `coder-logs5` (`57c2e52` e o commit do relato; Logs.6); espera revisão do delta e integração pelo planejador.
- Em curso: nenhum. Deltas de ferramenta do marco entregues na branch `coder-tools` (`0294abc` S16-B2, `00c2c38` Logs-B1/B2/D1, `9693fde` Stats-D1; relatos S16.59, Logs.3 e 3.36); espera revisão do delta e integração pelo planejador.
- Em curso: nenhum. V10.3 de `speed-round.md` (a medida antes do desenho do draw persistente, só estatística) entregue na branch `speed`: `d21af9cd..f0a53f8d` e o commit do relato V10.4; seis dos sete itens; o item 7 (páginas com handle escritas pelo jogo) parou numa lacuna de contrato (os bindings de uniform são escritos pela trás sem a trava que `OnCPUWrite` toma; saída proposta em V10.4, decisão do planejador); espera revisão do diff e o build do usuário (sacada do Ocarina com `EDEN_BACK_THREAD_STATS=1` e `EDEN_TEXTURE_TABLE_STATS=1`).
- Em curso: nenhum. V8.3 de `speed-round.md` (o memo do tamanho contíguo sobrevive a um mapeamento que não o toca) entregue na branch `speed`: `4b07f817..87193816` e o commit do relato V8.4; o commit E1 (salto pela página grande) não foi feito, motivo em V8.4; espera revisão do diff e o build do usuário (sacada do Ocarina: caminhadas por draw e os contadores novos).
- Em curso: nenhum. V9 de `speed-round.md` (V9.1: modo `quiet` de `native_acquire_fences`, contador de fences em voo sem as estatísticas, tempos por tipo na linha D5) entregue na branch `speed`: `5b15eb23..81b31c49` e o commit do relato V9.2; espera revisão do diff e o build do usuário (sacada do Ocarina com `quiet` contra o padrão).
- Em curso: nenhum. V7 de `speed-round.md`, passo 1 (V7.2: `RECORD_REVISION` e `TRANSLATION_REVISION`, impressão digital formato 2 com a tabela do lowering, compactação do `vulkan.bin` na carga, registro novo de chave cujo antigo falhou) entregue na branch `speed`: `4a82fe4d..e4b04c87` e o commit do relato V7.4; fica na branch até o revisor ver; espera revisão do diff e o build do usuário (Ocarina: cache não apagado, arquivo que não cresce entre duas partidas).
- Em curso: nenhum. V4 de `speed-round.md` (V4.3: medida de carga e de construção de shaders, esperas do Vulkan worker, `[Shaders] slow:`, compute no D2, bloco `shaders` na ferramenta) entregue na branch `speed`: `b1456cd2..3ee5b043` e o commit do relato V4.4; espera revisão do diff e o build do usuário (partida fria e quente do Ocarina com as estatísticas).
- Em curso: nenhum. V3 de `speed-round.md` (lote de V3.1: sem submit vazio, `TickWork` com atômico, staging de upload mantido, política `vk_pipeline_cache=auto|driver|app`) entregue na branch `speed`: `b31763e6..edd5bf71` e o commit do relato V3.2; espera revisão do diff e o build do usuário (contador `empty flushes skipped/s`; carga e quadros acima de 100 ms com `auto` e com `vk_pipeline_cache=app`).
- Em curso: nenhum. V2.1 de `speed-round.md` (caminho de apagar imagem: medida, `Invalidate` preguiçoso, índice reverso) entregue na branch `speed`: `1f7e5ce5..3a2cc6d9` e o commit do relato V2.1.1; espera revisão do diff (inclui o `IsRead`, decisão local dita lá) e o build do usuário (Ocarina andando, antes `1f7e5ce5` e depois `3a2cc6d9`).
- Em curso: nenhum. V1 de `speed-round.md` (política `native_acquire_fences=idle|force`) entregue na branch `speed`: `dd05584e..05b43bd8` e o commit do relato V1.3; espera revisão do diff e o build do usuário (Ocarina e Bananza contra o `dev` e contra `force`).
- Em curso: nenhum. Delta de R1-B1 e R5-B1 (`architecture-plan.md` 12.6.13) na branch `speed`: `cc9ec811`, `19a28463`, `441e89da` e o commit do relato (12.6.14); espera a revisão do delta dos dois [B] e o build do usuário (bloco `[Health]`).
- Em curso: nenhum. S16.44 (`native-shader-gaps.md`; política `compute_write_order=barrier|legacy`, porte próprio do Fritchii `57ed438cdc`) entregue na branch `compute-order`: `95fb80f6..d8b71b28` e o commit do relato S16.45; espera revisão do diff, integração ao `dev` e a rodada do Windows (validação, piscada, A/B Ocarina e Fire Emblem contra `legacy`).
- Em curso: nenhum. R7 de `architecture-plan.md` 12.6 (o passe de storage em quatro unidades em `ir_opt/global_memory/`, só movimento) na branch `refactor-lowering`, fora do `dev`: `dcac0847`, `b359ce8d` e o commit do relato (12.6.9); espera revisão do diff e o build do usuário (só compilação: a tradução é a mesma pela impressão digital).
- Em curso: nenhum. R5 de `architecture-plan.md` 12.6 (sinais de saúde e bloco `[Health]`) na branch `refactor-lowering`, fora do `dev`: `fde6ee85..91818e88` e o commit do relato (12.6.8); espera revisão do diff e o build do usuário (bloco no fim de uma partida fechada pelo menu).
- Em curso: nenhum. R4 de `architecture-plan.md` 12.6 na branch `refactor-lowering`, fora do `dev`: `440e7035..39afbb30` (12.6.4) e o delta do frontend Maxwell `a301ba63..8c037463` com o carregador explícito decidido pelo planejador (12.6.5); espera revisão do diff e o build do usuário.
- Em curso: nenhum. R1, R2 e R3 de `architecture-plan.md` 12.6 na branch `refactor-lowering`, fora do `dev`: `a4a82e49..c3c77c7f` (4 commits), relatos 12.6.1 a 12.6.3; espera revisão do diff e a decisão do planejador sobre a entrada no `dev` e as linhas de `AGENTS.md` 6 e 11 (texto proposto em 12.6.1).
- Em curso: nenhum. M17 fase 2, etapa B (`gpu-contract-inventory.md` 7.9.50), na branch `refactor-lowering`: `3dc6b0fd..cdb86cf0`, relato 7.9.51; aceite do zip cumprido (só os cinco computes mudam, zero não rastreado e zero descarte); espera revisão do diff e a rodada do Ocarina. Etapa A (`426ff4e8`, `a90ba798`, `a0cd294e`; relatos 7.9.47 e 7.9.49) espera revisão do diff.
- Em curso: nenhum. Chaves de bissecção de `native-shader-gaps.md` S16.37 (`alias_copy_upload`, `front_instance_loop`, `buffer_table_depth_compare`) na branch `refactor-lowering`: `76e2f1b0..72083ed2`, relato S16.38; espera revisão do diff e uma partida por chave.
- Em curso: nenhum. HMMA na AMD, etapa 1, entregue no branch `amd-hmma` (`hmma-design.md`, "Pedido AMD.1"), espera revisão, integração pelo planejador e a rodada do FE na RX 9070 XT. M17 fase 1 entregue (`gpu-contract-inventory.md` 7.9.43: `cf922880..047d9535`; 38 programas do Ocarina a zero acesso não rastreado), espera revisão do diff e a rodada do Ocarina fora da cabana com o A/B contra `native_table_pointers=off`. Passada de paridade de sombra entregue (S16.22: `8a335a5d`; zero vazamentos na ponta, controle em `29cdf14f` acusa os 175 `ISBEWR`). M15 entregue (S16.21: `0332423`, `4393817`), espera revisão e a porta no Windows. Cunhas do mesh resolvidas (S15.74: task e mesh sem subgrupo no perfil, lane 0; `3782668`; sem cunhas em `2fd0127`, S15.73); `5428491` (teste e recusas) espera revisão e Windows. Porta, heras e sombra: sem notícia depois da correção.
- Em curso: nenhum. S16.33 entregue (branch `refactor-lowering`, `b0d607ab..01ac4f15` e o commit do relato): caso oculto com host e perfil das máquinas reais (`EDEN_NATIVE_HOST_FACTS`) e leitor do cache de pipelines; espera revisão do diff e a decisão do planejador sobre a tabela A.5 (o padrão do caso continua o escrito à mão).
- Em curso: nenhum. Corrida G entregue (S16.28: `92423518..dc4b0b52` na branch `refactor-lowering`, rebaseada sobre o `dev` `395f6980` para avanço direto): operandos de registrador declarados, `Context::Reg` em todas as famílias, M18, verificador de vazamento; zero vazamento na ponta. M17 fase 1 entregue (`gpu-contract-inventory.md` 7.9.43: `cf922880..047d9535`; 38 programas do Ocarina a zero acesso não rastreado), espera revisão do diff e a rodada do Ocarina fora da cabana com o A/B contra `native_table_pointers=off`. Passada de paridade de sombra entregue (S16.22: `8a335a5d`; zero vazamentos na ponta, controle em `29cdf14f` acusa os 175 `ISBEWR`). M15 entregue (S16.21: `0332423`, `4393817`), espera revisão e a porta no Windows. Cunhas do mesh resolvidas (S15.74: task e mesh sem subgrupo no perfil, lane 0; `3782668`; sem cunhas em `2fd0127`, S15.73); `5428491` (teste e recusas) espera revisão e Windows. Porta, heras e sombra: sem notícia depois da correção.
- Próximo passo: S16.1 (ferramenta `native-lowering-diff` com o Fritchii e o modo por instrução), fase 1 de S16.2.1 · quem: codador · pronto quando: a tabela de S16.4 sai do zip inteiro.
- Depois, em ordem: `0x292`, `0x202` e `0x887`, se o planejador mandar (S15.65); S16 P1a.
- Bloqueio: nenhum.

## 2. Leia antes de agir

- `native-shader-gaps.md` S16.1 e S16.2.1; `perf-ledger.md` 0 se tocar caminho por draw; `handoff-template.md` 4.2.

## 3. Aguardando validação

nenhum (lugar único: `windows-pending.md`; o que esta entrega pede ao Windows está no fim de S15.65).

## 4. Passagens em aberto

- Para o revisor e o planejador: `d21af9cd` (cabeçalho puro), `84c56d50` (item 5), `a493d769` (item 6), `923a8113` (item 1), `92fb43f3` (item 3), `bad9c134` (item 2), `f0a53f8d` (item 4) (V10.3; relato `speed-round.md` V10.4, com o texto exato das seis linhas, seis decisões locais e a parada do item 7) · espera: revisão do diff e decisão sobre o item 7.
- Para o revisor e o planejador: `4b07f817` (cabeçalho puro), `87193816` (fiação e estatística) (V8.3; relato `speed-round.md` V8.4, com seis decisões locais e o motivo de não fazer o commit E1) · espera: revisão do diff.
- Para o revisor e o planejador: `5b15eb23` (contador), `ff17df74` (modo `quiet`), `81b31c49` (linha D5) (V9; relato `speed-round.md` V9.2, com seis decisões locais, entre elas a ordem acquire/release do contador) · espera: revisão do diff.
- Para o revisor e o planejador: `4a82fe4d` (item 1), `6dc2f0fb` (item 2), `f7d159db`, `52242ec9`, `2dae9db8`, `69e55e29` (item 3), `c01d0f28` (item 4), `e4b04c87` (item 5) (V7 passo 1; relato `speed-round.md` V7.4, com a coluna do lowering como segunda tabela sobre os programas nativos do zip, a análise de threads da troca do arquivo e seis decisões locais) · espera: revisão do diff.
- Para o revisor e o planejador: `b1456cd2` (item 6), `c0b00cd5` (item 1), `831a31a1` (itens 2 e 4), `ee43e674` (item 3), `7b5942c6` (item 5), `3ee5b043` (item 7) (V4; relato `speed-round.md` V4.4, com a ressalva do contador `bytes_written` do logger e seis decisões locais) · espera: revisão do diff.
- Para o revisor e o planejador: `b31763e6`, `ea46a651` (item 1), `95a5b82e` (item 2), `50f5ffaa` (item 3), `0f3131f5`, `edd5bf71` (item 4) (V3; relato `speed-round.md` V3.2, com a correção da contagem de mutações da mensagem de `0f3131f5`) · espera: revisão do diff.
- Para o revisor e o planejador: `1f7e5ce5`, `75f07a8d`, `3a2cc6d9` (V2.1; relato `speed-round.md` V2.1.1, com o caso do bitmap lido fora do `Read` resolvido por `IsRead`) · espera: revisão do diff.
- Para o revisor e o planejador: `dd05584e`, `5b8f7ead`, `b1f364ea`, `05b43bd8` (V1; relato `speed-round.md` V1.3; o `command-list-harness` não compila desde `84c9e69c`, preexistente, dito lá) · espera: revisão do diff.
- Para o revisor e o planejador: `cc9ec811`, `19a28463` (R1-B1) e `441e89da` (R5-B1) na branch `speed` (relato `architecture-plan.md` 12.6.14; o retorno do Catch2 é o de asserções falhadas, não de casos, decisão local dita lá) · espera: revisão do delta.
- Para o revisor e o planejador: `95fb80f6..d8b71b28` (S16.44; relato `native-shader-gaps.md` S16.45; achado lateral do `BlitImageHelper` lá) · espera: revisão do diff e integração ao `dev`.
- Para o revisor e o planejador: `dcac0847`, `b359ce8d` (R7; relato `architecture-plan.md` 12.6.9, com a lista das linhas que não são movimento) · espera: revisão do diff.
- Para o revisor e o planejador: `fde6ee85..91818e88` (R5; relato `architecture-plan.md` 12.6.8, com a linha sugerida para `AGENTS.md` 6 e uma nota sobre o texto de Windows de 12.6.6) · espera: revisão do diff.
- Para o revisor e o planejador: `440e7035`, `bb8a6c7a`, `bfe98c22`, `39afbb30` (R4; relato `architecture-plan.md` 12.6.4) e `a301ba63`, `224b1b64`, `8c037463` (delta do frontend Maxwell; relato 12.6.5) · espera: revisão do diff.
- Para o revisor e o planejador: `a4a82e49`, `6cf77d5f` (R1), `6e0820c3` (R2), `c3c77c7f` (R3) (relatos `architecture-plan.md` 12.6.1 a 12.6.3) · espera: revisão do diff e integração.
- Para o planejador e o revisor: `426ff4e8`, `a90ba798`, `a0cd294e` (M17 fase 2, etapa A; relatos `gpu-contract-inventory.md` 7.9.47 e 7.9.49; desenho ajustado em 7.9.48) · espera: revisão do diff.
- Para o planejador e o revisor: `3dc6b0fd..cdb86cf0` (M17 fase 2, etapa B; relato `gpu-contract-inventory.md` 7.9.51) e `76e2f1b0..72083ed2` (chaves de S16.37; relato `native-shader-gaps.md` S16.38) · espera: revisão do diff e integração ao `dev`.
- Para o revisor: `fc713ed`, `1b8f10a`, `98438f9`, `e0e5184`, `746db98`, relato S15.65; e `f3023d0`, `6f846c6` `73ec512`, `3782668` e `5428491` (S15.71, S15.74) · espera: revisão do diff.
- Para o revisor: `c0562ae`, `e9c69cb`, `8630bc2` (S16.16 H2a, H3, M-2; relato `native-shader-gaps.md` S16.17) · espera: revisão do diff.
- Para o revisor e o planejador: `4ec72ae` (caso oculto cobre fragmento, vértice e geometria) e a medida da parte B (relato `native-shader-gaps.md` S16.19; o host dos laços de compute, task e mesh não é o da NVIDIA, decisão pedida lá) · espera: revisão do diff e decisão.
- Para o planejador: os cinco programas que ainda param em `0x292`, `0x202` e `0x887` (S15.65) · espera: decisão.
- Para o revisor e o planejador: `8a335a5d` (ferramenta `shadow_parity.sh`, guarda 3 de S16.20.2; relato `native-shader-gaps.md` S16.22) · espera: revisão do diff e decisão sobre o balde (d) e a guarda 2.
- Para o revisor e o planejador: `0332423` e `4393817` (M15, sombra do dado do `ISBEWR` e dos outros operandos de dado; host da NVIDIA no caso oculto; relato `native-shader-gaps.md` S16.21) · espera: revisão do diff, linha M15 de S16.9 e partida do Ocarina na porta da cabana.

- Para o revisor e o planejador: `92423518..dc4b0b52` (corrida G; relato `native-shader-gaps.md` S16.28; três `[FIX]` só de recusa, sem `CACHE_VERSION`) · espera: revisão do diff, avanço do `dev` e a linha M18 de S16.9.
- Para o revisor: `a31d5ec1`, `3f6249e1`, `b7ef48d6`, `047d9535` (M17 fase 1; relato `gpu-contract-inventory.md` 7.9.43; afastamentos de 7.9.42 ditos lá) · espera: revisão do diff.

- Para o revisor e o planejador: `a1cbe5fc`, `d4cc1681`, `01ac4f15` (S16.33: fatos do host, réplica do construtor do `PipelineCache` no caso oculto, leitor do cache de pipelines; relato `native-shader-gaps.md` S16.33) · espera: revisão do diff e decisão sobre a tabela A.5.
- Para o revisor e o planejador: `0a69915`, `2f6818d` no branch `amd-hmma` (HMMA por software onde o estágio exige 32 lanes; relato `hmma-design.md` "Pedido AMD.1", com três deixas) · espera: revisão do diff e integração ao `dev`.

## 5. Decisões vigentes

- `msvc-check` com saída 3 (clang falhou) não é "0 achados" (`tools/msvc-check/README.md`).

## 6. Aberto

`docs/backlog.md`.

## 7. Retirado

nenhum.

## 8. Armadilhas desta tarefa

- Impressão digital: mudança que só acrescenta campos à linha do `EDEN_NATIVE_INFO_REPORT` usa `fingerprint.sh check-modules` e regenera o arquivo no mesmo commit (R4). Disco da sessão apertado (~1,5 GB livres): reaproveite `scratchpad/refblocks/fp`.
- Impressão digital da tradução: `NATIVE_MESH_SIRIT=<sirit v1.0.5> sh tools/native-shader-harness/fingerprint.sh check` (~1 min depois do primeiro build; o dump de IR do zip passa de 1 GB, por isso fica de fora).
- Caso dos dumps: `NATIVE_IR_TEST=native_shader_captured.cpp ir_suite.sh`. Armadilhas antigas: `history/coder-handoff-2026-11-12.md`.
- O `tempo` remoto guarda um braço de A/B de outra sessão: não sobrescreva; código provisório vai como patch em `docs/history/`.

<!-- moved from docs/handoff-coder.md on 2026-12-02 by the coder (FN2): section 1 as it was -->

# Handoff do codador, seção 1 até 2026-12-02 (texto como estava)

## 1. Agora

- **Delta do `EDEN_REPORT_VERSION_READ`** entregue em `critical-path-study.md` 10.98 (peça 1; dominante não fechado,
  candidato WFI); aguarda a linha do Windows (`handoff-tester.md` 1).

- **E1** entregue nas duas partes (`critical-path-study.md` 10.8 e 10.9); delta de 10.12 (B1, B3, B4) em 10.13; E1-A-B1 de 10.18 (IDs estáveis nas ações de syncpoint) entregue em 10.20, aguarda revisão do diff. **E1-A-B2:** passos 1 e 2 de 10.14 entregues (10.15); passo 3 pelo adendo 10.16 entregue (10.17): sessões e `audio_core` destruídos depois da Fase 4; adiamento dos desmapeamentos pelo adendo 10.19 entregue (10.21); os resíduos de 10.22 pelo adendo 10.23 (`MapSparse`, reuso de faixas, barreira de corpos em andamento, guarda do nulo) entregues em 10.25 (branch `coder/e1-a-b2-10-23`, sem push); o último resíduo (10.26: mapa ou reserva sobre liberação retida) recusado na janela em 10.32 (branch `coder/e1-a-b2-10-26`, sem push; STOP em `HeapMapper::Map`); o lote que libera e remapeia (10.33) recusado inteiro em 10.35 (branch `e1-batch-refusal`, sem push; STOP no despejo de `NvMap::PinHandle`); aguarda revisão do diff.

- **E1-A-B2 (fecho de 10.36)** entregue em 10.41 e **D1** em 10.42, os dois no `dev` e pré-revisados (10.40); aguardam o revisor e o Windows. Próximo: **E2-2** (`inbox/coder.md`). **D1 delta** (10.47) entregue em 10.50 (branch `coder/d1-delta`, sem push; `4f0b634..41eb8b9`).

- **E2-2** (`e2_samples_budget=off|e2-2a|e2-2`, padrão `off`) entregue em `critical-path-study.md` 10.45 (branch `coder/e2-2-samples-budget`, sem push); aguarda a pré-revisão, o revisor e o A/B (`windows-pending.md`).

- **DS-1** (servidor de depuração portado do Lichii) entregue; aguarda revisão do diff (`inbox/reviewer.md`). Numa sessão na máquina do usuário, o agente dirige o jogo por `tools/debug-server/debug_mcp.py` (`debug-server.md` 1).
- Micro-delta final **BC4-B5** (QC-1) entregue em `0991ef8` (`draw-path-plan.md` 32.112); aguarda revisão do diff. BC3-B7 e BC4-B1 aprovados (32.113).
- Próximo na fila: Bloco Crítico 4 (32.100).
