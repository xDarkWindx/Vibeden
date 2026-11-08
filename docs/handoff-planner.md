# Handoff do planejador

Estado atual e ponteiros. O histórico (rodadas, revisões, prompts, os anexos A e B) está em
`docs/history/planner-2026-11.md`; consulte só quando uma dúvida concreta pedir.

## 0. Cabeçalho

- Papel: planejador. Seção 2 do `AGENTS.md` revista em 2026-11-08 (rodada única; sem recomendação de modelo). Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`, depois da revisão `637f0d8` da 5.2 e
  da decisão do usuário. Ponteiros atualizados pelo revisor sobre `dfbaec8` (plano 5.20, marco L4 vencido).
- `main` em `12c3db1` (marco do T4.3 mais as duas correções do CI Linux); o `dev` está à frente só com a L4 e docs.

## 1. Estado

- **Marcos vencidos e validados no Windows** (registro no anexo B do histórico):
  - D1, T4.0, T4.1; grão segurado de 4 B como padrão (`bb19cfd`); linha `held_write_grain` (`12e25be`); FrameStats
    (`9554617`, `534c146`); confiabilidade do diagnóstico (`list-diag-design.md` 12); `tools/windows/vibeden.ps1`;
  - T4.2, teste de integração do rastreador com a reordenação (`t4-coherence-fix-plan.md` 10): H1, H2a, H2b e H3
    confirmados no modelo;
  - T4.3, conserto M1/M2 (`t4-coherence-fix-plan.md` 11): MSVC `tests.exe "[upload-reorder]"` 87 casos em `61c20f6`;
    A/B FE e Bananza alternado sem regressão demonstrada.
- **L4 onda 1: marco vencido.** Produção, R1/R2/C4388 e R3 aceitos (5.16–5.20); validações Windows de 5.17
  concluídas. `2bd7419` propaga falha da ação `tests` com log/ambiente preservados e mantém o menu aberto.
- **CI:** `12c3db1` passou nos dois jobs (execução 42410573825: Windows e Linux AppImage). O CI Linux está resolvido.
- **`main` avançado até o `dev`** no marco da L4 (sem merge).
- **Perfis do exemplo enxugados:** as validações já feitas (`pol-*`, `invalid8`, `nostats*`, `diagbad`) ficaram comentadas;
  `grain4` saiu (igual ao `base`); `legacy64` e `blkcmp64` usam `EDEN_POLICY`. O `vibeden.local.psd1` do usuário não muda
  sozinho.

## 2. Leitura para continuar

`AGENTS.md`; este arquivo; a linha da tarefa em `AGENTS.md` 9. Para a L4: `l4-policy-design.md` 5.14 (contrato), 5.15
(entrega) e 5.16 (revisão).

## 3. Próximos passos, em ordem

Rumo decidido pelo usuário em 2026-11-07: `architecture-plan.md` 5.2, ordem em 5.2.2.

1. **Feito (L4):** 5.10 validado; A/B no FE (+1,0%) e no Pokopia em ordem invertida (+1,4%), custo pequeno dentro
   do orçamento (5.17); MSVC `tests.exe "[policy-pure]"` 38 casos/304 asserções passam. Perfil novo em
   `back-thread-split-plan.md` 3.23 (FE e Pokopia); falta o Bananza.
2. **Adiado pelo usuário para os ajustes finais: ensaios isolados** (5.2.2, item 1), um de cada vez, mesmo commit nos dois braços:
   - B1, LTO: `Pai` sem LTO e `Main` com `-DENABLE_LTO=ON`, no mesmo commit. Os `CMakeArgs` do `vibeden.local.psd1`
     valem para as duas árvores: compilar o `Pai`, trocar o argumento e compilar o `Main`. Conferir
     `ENABLE_LTO` e `CMAKE_INTERPROCEDURAL_OPTIMIZATION` no `CMakeCache.txt` de cada `build`, sem mudar opções de
     ponto flutuante. AVX2, PGO e clang-cl só se o LTO justificar.
   - B2, triagem de SMT por afinidade do processo (sem rebuild): um braço normal, outro com a máscara de um lógico por
     núcleo físico depois do start. Declarar a interferência: menos lógicos para shaders e threads do jogo. Afinidade
     por thread, se valer, vira política de sessão na L4, com log da topologia.
3. **Lote 3 revisto separadamente:** `a625ee8` (7.7) bloqueado: lookup do pool na thread de fencing
   concorre com realocação/coleta; destino do novo throw NotFound precisa ficar explícito (inventário 7.7.3).
   Corrigir/testar propriedade antes do aceite. **Planejador conferiu (7.7.4)** e achou um ponto a mais: o VMA é
   `EXTERNALLY_SYNCHRONIZED` (`vulkan_device.cpp:744`), então invalidar pela VMA na fencing também é proibido. Desenho
   em 7.7.4 (descritor de invalidação imutável na ref, `vkInvalidateMappedMemoryRanges` direto, sem busca nem throw);
   desenho aprovado com ajustes obrigatórios em **7.7.5** (revisor, sobre `dcbb939`). **Prompt ao codador enviado
   (2026-11-08)** sobre `ba45a17`: implementar 7.7.4 com os ajustes 1–5 de 7.7.5. Planejador
   conferiu a ordem de destruição (`vk_rasterizer.h`: `staging_pool` antes de `fence_manager`), a VMA v3.3.0 do
   `cpmfile.json` e `UNREACHABLE_MSG` (`common/assert.h:36`). **Entregue (2026-11-08):** `37ef65a` (produção), `33528b6` (testes), `3d11fe6` (relato 7.7.6); FrameStats 45 casos nos três builds, 7 mutações derrubadas (relato do codador). Planejador conferiu por leitura: faixa e estados de `staging_invalidate.h` batem com 7.7.5 itens 1–3; pool sem busca nem VMA no `Invalidate`; `vkInvalidateMappedMemoryRanges` carregado no dispatch (`vulkan_wrapper.cpp:232`); Download sempre `MAPPED` (`vulkan_memory_allocator.cpp:110-112`). Ponto aberto do codador (refs síncronas × `TickFrame`): `FlushRegion` síncrono vira comando da thread da GPU (`gpu_thread.cpp:137-141`) e o `TickFrame` roda no fim do `Composite` (`renderer_vulkan.cpp:275`); a hipótese é mesma thread, sem janela, e a condição é anterior à entrega. Falta o revisor confirmar. **7.7 fechado:** B1 retirado (7.7.9, restrição em 7.7.6), B2 aprovado (7.7.10). **Validado no Windows (7.7.11):** build e MSVC `[invalidate]` 9/4044; log `host-coherent=sim`, 0 invalidações não coerentes (ramo não coerente não exercitado na RTX); A/B sem regressão demonstrada (FE −1,7%/−5,0% µs/draw com ruído Main×Main de 3,4%; Pokopia +1,9%, uma rodada). `main` avançado até `aecc2f0` (marco do 7.7); braço `temp/ab-7.7-pai` apagado pelo usuário. **Próximo (decisão do planejador, 2026-11-08):** diagnóstico do dono do `Composite` (7.8), que destrava o A3/A4; depois A3+A4. O custo da A2.1 (desligada) não ganha A/B próprio: vai na próxima medição que já for acontecer (AGENTS 2, "Quando testar"). `6394ceb` (A2.1) aceito por leitura (auditoria A2.3), pendente
   build/log/custo Windows. Há checks/guard desligados, sem contagem/stamps/formatação nova. Validar os itens
   separadamente; A/B com stats desligados usa CSV/profiler, não a métrica BackStats ausente. Critérios nos docs.
4. **A3 + A4 numa fatia (em curso desde 2026-11-08: rascunho do desenho pedido ao codador):** o consumidor de command list da 13.2, em diagnóstico, com tipos mínimos e o adaptador do dono atual.
5. **Primeira fatia da pipeline:** pacote de draw na mesma thread, preservando submissões (5.2.2, item 4).
6. Fora da linha principal: L5 mínima (`EDEN_NX2_RESETFIX`), A (download antigo), Ocarina (`implementation-plan-audit.md` A1).

## 4. Proposta do usuário (2026-11-07): decidida, ver `architecture-plan.md` 5.2

Reimplementar a thread de trás, o gargalo do FE, logo depois da arquitetura básica funcional, incluindo os locks dos
caches. Fatos que a decisão precisa usar (graus nos docs citados):
- O FE é limitado pela trás: 10,85 µs por draw, ~83% ocupada, ~3.740 draws por quadro, 20,5 FPS; para 30 FPS, −28%
  de trabalho por quadro (medido, seção 5 abaixo e `back-thread-split-plan.md`, resumo).
- Locks (medido no eden-fefw, 1.12, `back-thread-split-plan.md` 3.8 e 3.13): o lock do draw fica seguro 44-47% do
  tempo; esperar e soltar custam ~7% da trás; ~135-140 mil `OnCPUWrite`/s das threads do jogo pegam o
  `buffer_cache.mutex`. A revisão 5.2 corrigiu "só para consultar": há também alteração de rastreio e invalidações.
  Pegar o lock antes (F) só mudou o custo de lugar. O item L nunca foi medido. Os números são de antes do Vibeden:
  refazer com `EDEN_BACK_THREAD_STATS=1`.
- Nenhuma opção estrutural sozinha leva o pior ponto a 30 (`back-thread-phase3-design.md` 5); B exige o pacote de draw
  com registradores **e** memória por posição do consumidor (`future-optimizations-plan.md` 2), que é o contrato que o
  protótipo 13.2 começa.
- `architecture-plan.md` 6 agora preserva split/dono nas primeiras fatias e remete à 5.2 para a substituição gradual,
  condicionada aos contratos; o desenho da troca de dono continua aberto.
- **Complemento do usuário (2026-11-07):** a pipeline reescrita deve ficar desacoplada da arquitetura e do código
  legados, depois de tudo testado. Leitura do planejador, a discutir: desacoplar do código legado, não dos contratos
  (`architecture-plan.md` 2.2 e 2.3); o caminho novo convive com o antigo, escolhido por política da L4. A revisão
  5.2 aceita o legado como referência diferencial, com testes independentes para os defeitos conhecidos; ele não
  é prova de correção. Critérios para retirar cada fatia em 5.2.2.
- **Ferramenta candidata:** o servidor de depuração do Eglantine (`docs/nx2/debug-mcp.md` no `nx2`, porte do Lichii
  #111/#184; `future-optimizations-plan.md` 9). A captura de frame com manifesto e o profiler por amostragem da `GPUBack`
  serviriam de evidência diferencial e medida para a reescrita. O Vibeden não tem nenhuma das peças (conferido por
  grep). Perfil pode começar com ferramentas existentes; captura que altera sincronização é item de contrato.

## 5. Decisões vigentes

| Decisão | Evidência | O que a derrubaria | Fonte |
| --- | --- | --- | --- |
| Grão segurado de 4 B como padrão; 64 B por `EDEN_DIRTY_GRAIN=64` | FE −0,3% em draws/s; tempo da trás por draw: FE +0,2%, Bananza +1,6%, Pokopia +1,1%; FPS igual; `blkcmp` a 4 B sem faixa em risco nos dois jogos | perda acima de 5% num jogo; perda de bytes a 4 B | `history/planner-2026-11.md` 4.1 |
| O 4 B é mitigação, não coerência exata | G abaixo de 4 B ou desalinhado continua; `blkcmp` amostra 1/8 e tem `notice_overflow` alto | — | `t4-coherence-fix-plan.md` 4.1 |
| Para levar o padrão além do `dev` com afirmação de custo no Bananza, falta um método que resolva 5% em draws/s | variação de 4,7% a 15,7% entre rodadas iguais | o tempo por draw já resolve a trás; falta o custo do escritor | idem |
| D1, T4.0, T4.1 sempre ligados | correções de bug e UB; harness; A/B | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | solução genérica | `history/planner-2026-11.md`, Anexo A 7.4 |
| Medir em `Release`, nos dois braços | `RelWithDebInfo` fica fora das opções do projeto (`/Ob1`, link incremental) e usa outro `sirit` | — | `src/CMakeLists.txt:139-148`, `CMakeLists.txt:235` |
| Rumo depois da L4: base por caminho, A3/A4 juntos num consumidor real, pacote de draw na mesma thread antes de concorrência; filtro de páginas e servidor de depuração completo opcionais; HLE de macro por identidade do programa, com equivalência de efeitos | revisão `637f0d8`, premissas conferidas no código, decisão do usuário | perfil novo com o limite fora da trás; ensaio B1/B2 que mude a meta | `architecture-plan.md` 5.2 |
| Fluxo por efeito da mudança e lotes | acordo com usuário e revisor | — | `AGENTS.md` 2 |
| Testar só com algo a ver, chance real de erro ou degradação; harness só da área tocada; revisor não repete execução sem suspeita; Windows em lote, jogo e A/B só quando o caminho pode mudar | decisão do usuário (2026-11-08) | um erro que só um teste dispensado teria pego | `AGENTS.md` 2 |
| Desenho de contrato em rodada única: revisor rotula [B]/[D]; planejador fecha no doc; volta ao revisor só o delta (contestação de [B] ou mecanismo/dono/contrato/escopo novo); prompt aponta para o commit do fechamento sem repetir o doc; sem recomendação de modelo/esforço | decisão do usuário (2026-11-08); histórico: a revisão de desenho já era de uma rodada (10.5.13, 11.5.11, 5.14, 7.7.5); as passagens a mais vieram da revisão do pedido (T4.2), da conferência separada, da classe errada (7.7.1) e das rodadas de diff (L4 R1–R3) | um erro de desenho que só apareça no diff e custe mais que a rodada economizada, de forma repetida | `AGENTS.md` 2 e 10 |

## 5.1 Fatos medidos que orientam o trabalho

- **FE é limitado pela thread de trás, não pela GPU:**
  - 5700X com RTX: 10,85 µs por draw e 20,5 FPS;
  - 5800X3D com RX 9070 XT: 10,36 µs e 21,5 FPS. A GPU muito mais forte rendeu os mesmos 5% da CPU;
  - nos dois, a trás fica ~83% ocupada, então ~17% do tempo é espera;
  - o quadro custa `draws por quadro × tempo por draw ÷ busy`.
- O CSV de quadros bate com a contagem de `queued for display` do log, com diferença de até 0,01 FPS.
- O `semtitulo` no CSV vem de carregar o jogo pelo arquivo `main`, que não tem NACP (`Failed to read title for ROM!`,
  `core.cpp:366`). O ID aparece em `Loading ... program (<id>)`.

## 6. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| Dono do `Composite` (marco vencido; o `main` avança junto com o S1 validado): ações de syncpoint executam `Composite`/`TickFrame` fora da thread da GPU (vídeo/VIC); pool e scheduler sem trava | passo 1 entregue, validado no Windows (7.8.3) e aprovado (7.8.4, deixas D1–D4; D3: `RecordOwner` também roda por draw, custo entra na próxima medição conjunta); fica como hipótese com aviso sempre ligado; conserto vira contrato se houver divergência | `gpu-contract-inventory.md` 7.8 |
| S1: `RED` com tipo ≠ U32 (dispatch de compute do FE pulado) | entregue (`4eb543a`, S1.1); B1 do revisor (S1.3, S32 INC/DEC) corrigido pelo planejador em `29f34a6` (S1.4); Windows validado (S1.5); revisão do delta aprovada (`dc97953`); **marco: `main` avançado com 7.8 e S1** (`tests.exe [red-type]`, FE na cena dos ~70 s) | `native-shader-gaps.md` S1 |
| T1: tudo aprovado; G3 validado no A/B (T1.8: +1,6%, dentro do orçamento, 0 limite). Falta só `tests.exe ~[.]` no Windows (a rodada de `fe77932` não executou por aspas no filtro): vai no próximo build; depois, marco e `main` | junto do próximo build | `test-suite-health.md` T1.8 |
| G4 `[udp-local]`: servidor falso em loopback (`bbe242c`), sem confirmação no Windows | **baixa** (decisão do usuário: fora do trabalho de GPU) | `test-suite-health.md` T1.7–T1.8 |
| Riscos sem defeito observado: `UpdatePagesCachedBatch` funde faixas sobrepostas; `registered_processes` vazio sem guarda | baixa | `test-suite-health.md` T1.1 |
| S2: `INC`/`DEC` inteiros de `RED`/`ATOM` viram leitura no recompilador Maxwell (silencioso) | baixa até haver evidência de uso; decisão do mecanismo pendente | `native-shader-gaps.md` S2 |
| Leituras de memória de dispositivo não mapeada (`device_memory_manager.inc:514`, faixas de 17 páginas parcialmente mapeadas) durante o jogo, FE e Bananza, nos dois braços do 7.7 | investigar depois; preexistente | zips `...232922`, `...235302` |
| Bananza: depois do vídeo, o jogo devolve a imagem ociosa ~41 mil vezes/s até sair (`native_video_decoder.cpp:728-741`, 1,36 milhão em 33 s), cada uma chama `PumpOutput`: CPU gasta numa thread de serviço, custo não medido | investigar depois (desempenho) | zip `...235302` |
| Bananza: avisos `Native channel suspended/resumed` ~40/s cada (`puller.cpp:168,248`), fluxo normal registrado como Warning | mecânica candidata: contador + aviso limitado | zip `...235302` |
| 7.5: contador de oclusão zerado a cada submissão (Frizti `e44ee5c7`, Eglantine `226f92afd`) | contrato, próximo | `gpu-contract-inventory.md` 7.5 |
| A: download antigo sobre escrita pendente (Lichii `f06e901a`, Eglantine `fe2cd8be2`) | contrato | `t4-coherence-fix-plan.md` 2 |
| H1-b: clientes de `ObtainCPUBuffer` escrevem pela GPU sem marca | proposta de item T4.3b | `t4-coherence-fix-plan.md` 11.5.5 |
| Resíduo do T4.3: escritas de storage de submissões anteriores protegidas só pela marca e pelo `IsFree` | hipótese declarada | `t4-coherence-fix-plan.md` 11.5.1 |
| `Composite` fora da thread que grava (`native_video_decoder.cpp:129`, `cdma_pusher.cpp:111`): `Flush` sem trava e `TickFrame` intercalando com a gravação. O Eglantine `23457ccf7` consertou um crash da mesma família | hipótese, a verificar por leitura; precondição de qualquer mudança no dono do scheduler | `t4-coherence-fix-plan.md` 10.5.12, `future-optimizations-plan.md` 9 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl` (`gpu.cpp:357-369`); a GPU é destruída antes do `Host1x` (`core.cpp:458-459`) | latente, hipótese | `frame-stats-design.md` 8.4 |
| O log descarta em silêncio o que chega antes de `Log::Initialize` (`logging.cpp:427`) | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B: trocas de transformação contadas (`guard`), não medidas em tempo | medição | `history/planner-2026-11.md` 4.1 |
| G residual: escritas menores que 4 B ou desalinhadas | declarado | `t4-coherence-fix-plan.md` 4.1 |
| Auditoria código/plano para Ocarina e desempenho (A1–A7) e estudo Lichii | critérios locais antes dos itens; sem port | `implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md` |
| Renome: validar instalação nova e modo portátil no Windows, sem migração (C1 não bloqueia) | validação do usuário | `history/reviewer-2026-11.md` 1 |
| `EDEN_CPU_WRITE_PAGES` ainda no código, rejeitado | remoção mecânica | `l4-policy-design.md` |
| Pasta de save `0000000000000000` modificada em 07/11 00:41 | hipótese, olhar se repetir | — |
| Carregamento longo do Pokopia (~66 s até a cena) | não investigado, a pedido do usuário | `history/planner-2026-11.md` 4.1 |
| `gpu_accuracy: High` no Bananza: split desligado, travadas de até 1,3 s, triângulos pretos | observação | idem |

## 7. Retirado (recente; o resto em `history/planner-2026-11.md` 8)

| Conclusão | Por que caiu |
| --- | --- |
| "O grão de 4 B custa −6,9% no FE" | não se repetiu em rodadas alternadas (−0,3%) |
| "O 4 B piora p99 e 1% low no Bananza" | rodadas curtas; nas longas, iguais |
| "O `semtitulo` vem da ordem de encerramento" | vem de carregar pelo `main`, sem NACP |
| "O `PerfStats` não é alimentado no FE" | o compositor chama `EndSystemFrame` (`nvdisp_disp0.cpp:104`) |
| "H1, H2a, H2b e H3 abertos, o T4.2 decide" (ainda listado no Aberto até 2026-11-07) | o T4.2 os confirmou no modelo e o T4.3 os consertou (M1/M2) |
| "A contaminação entre sessões do diagnóstico é impossível por construção" | `gpu.cpp:192-195` chamava `State()` três vezes; resolvido pelo vínculo de sessão |

## 8. Armadilhas

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores (`E:\GitRepos\vibeden-tools`), para sobreviver a um checkout.
- Perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1` do usuário.
- O clone da sessão pode vir raso: `git fetch --unshallow origin dev` antes de procurar um SHA dos docs.
- `vibeden.ps1 tests` usa `TestBuildDir`/`TestFilter` do config; um `vibeden.local.psd1` antigo não os tem e cai nos
  padrões (`build-tests`, todos os testes): acrescentar `TestFilter`.
- A primeira partida de uma build nova, ou num PC novo, compila shaders: compare a segunda.

## 9. Como verificar

`AGENTS.md` 6. Esperado hoje: list-diag 135 casos (132 + 3 `[!shouldfail]`) em cada um dos 10 `run`; uploads 87 casos,
nenhum `[!shouldfail]`; L4 38 casos por execução pura, 15 processos isolados, 35 mutações.
