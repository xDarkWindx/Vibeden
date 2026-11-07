# Handoff do planejador

Estado atual e ponteiros. O histórico completo (rodadas, revisões, prompts, Anexo A) está em
`docs/history/planner-2026-11.md`; consulte só quando uma dúvida concreta pedir.

## 0. Cabeçalho

- Papel: planejador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`. O commit deste arquivo é o último do `dev`.

## 1. Estado

- **Pronto e validado no Windows:**
  - D1, T4.0 e T4.1;
  - grão segurado de 4 B como padrão (`bb19cfd`, `e35e4b6`), `EDEN_DIRTY_GRAIN=64` para o legado;
  - linha de início `held_write_grain` (`12e25be`);
  - FrameStats (`9554617`, `534c146`);
  - confiabilidade do diagnóstico (`list-diag-design.md` 12: `3eee4d4`..`733ee48`, ajustes `5fa361d`, `60691bb`,
    `328f3f5`), validada no lote 2 (seção 3);
  - `tools/windows/vibeden.ps1`;
  - o fluxo do `blkcmp` extraído (`44c85cc`, `b3e24a1`, `816c7d4`): aprovado pelo revisor; build `dbf5895` no FE,
    0 de 0 elegíveis e conservação com resíduo 0, como antes (`history/planner-2026-11.md` 4). Harness: 135 casos
    (132 + 3 `[!shouldfail]`) nos 10 `run`.
- **Em curso:** T4.2, o teste de integração do rastreador com a reordenação. Pedido de desenho ao codador em
  `t4-coherence-fix-plan.md` 10, ajustado pela revisão 1 do revisor: hipóteses H1, H2a, H2b e H3, modelo de
  sincronização (não de serialização) e critérios de mutação e de `[!shouldfail]`.
- **Desenho do codador entregue** (`a217bc8`, `dc6b607`; `t4-coherence-fix-plan.md` 10.5). O planejador conferiu os
  fatos em 10.5.12. **Revisão concluída sobre `f2d6e11`: aprovado com ajustes obrigatórios em 10.5.13**, que decide
  os quatro pontos e as três perguntas do codador. Sem código nem execução nesta revisão.
- **T4.2 implementado** (codador; rebase do planejador sobre `351b775`, sem conflito, só docs no meio): `ca91193`,
  `1d3f439`, `752eb30` (código), `8d8fa7e` (harness), `b50131e` (docs, 10.6). O planejador leu o diff de produção:
  adaptadores fiéis (capturas, `Enabled()`, `FindBuffer(..., false)`, render pass só no ramo em ordem). Conferiu de
  passagem o harness novo (53 | 48 + 5, seis execuções); não refez mutações nem o `list-diag-harness` (`AGENTS.md` 2).
- **Primeiro build do usuário:** falhou em `vk_buffer_cache_base.cpp`: a instanciação explícita do `BufferCache` compila todo
  membro comum do `UploadEnv`, e o `Buffer` do Vulkan não tem `ImmediateUpload`. O planejador fez dele um template de membro
  (mecânica: só para compilar; caso mínimo reproduzido e corrigido com g++). Falta o build seguinte.
- **Revisão do diff (`4184d0e`, 10.7): não aprovada por R1–R3, todos no harness**. R1: escopo de memória ampliado como o de
  execução. R2: cobertura de faixa por várias barreiras. R3: sujeira da CPU por byte, a produção usa páginas de 4 KiB. Conferidos
  pelo planejador (`upload_reorder.cpp:251-258`, `:284`, `:298`, `:508`; `word_manager.h:164-166`). Adaptadores e receitas aceitos;
  o A/B do custo pode correr em paralelo, porque R1–R3 não tocam produção. O alvo `tests` exige `YUZU_TESTS=ON` e build explícito.
- **R1–R3 corrigidos no harness** (codador: `514437a`, `1a5d957`, `8630d3e`; 10.8): 65 casos, 60 + 5 `[!shouldfail]`; 7 dos 11
  casos novos falham no detector anterior; 21 mutações. Sem produção tocada (conferido no diff). Lido pelo planejador, não refeito.
- **A/B do custo, tentativa 1 (2026-11-07 13:19, usuário; FE): inválida.** O braço `Pai` rodou `da4273c` (build de 06/11 21:52),
  120 commits antes do `351b775` e com outro grão; o `Main` rodou `1a71222` (`grain-4`). Tempo da trás por draw (5 relatórios
  depois do início da cena): 11,024 µs contra 11,053 µs, mas a comparação mistura grão e 120 commits. Não conta. Refazer
  com o `Pai` recompilado em `351b775` (conferir pela versão no log).
- **A/B do custo, tentativa 2: válida** (`351b775` contra `1a71222`, FE, uma rodada por braço): 10,985 contra 10,957 µs/draw
  (−0,26%), draws/s +0,37%. Não foi demonstrada regressão na janela, com resolução de ~2% (`history/planner-2026-11.md`, antes da
  seção 5).
- **Revisor aprovou R1–R3** (10.9, `afeca6e`). Os cinco arquivos de produção já compilaram no MSVC: o `Main` do A/B (`1a71222`)
  foi compilado e rodou o FE.
- **Primeiro build do alvo `tests` no MSVC:** falhou em `native_shader.cpp:9761-9762` (C4389, promovido a erro por `/we4389`;
  teste antigo, nunca compilado no Windows). Corrigido pelo planejador com literais sem sinal (mecânica). Outros arquivos de
  teste podem ter falhas do mesmo tipo: o ninja parou no primeiro.
- **Marco do T4.2 vencido (2026-11-07):** `tests.exe "[upload-reorder]"` no MSVC (usuário, `29259db`): 65 casos, 60 + 5 esperados,
  5594 asserções, igual à nuvem na ordem declarada. Revisor aprovou (10.7, 10.9), A/B sem regressão demonstrada, produção
  compilada no MSVC. O `main` avançou até o `dev`, sem merge.
- **Em curso: T4.3, conserto de H1/H2a/H2b/H3.** Pedido de desenho ao codador em `t4-coherence-fix-plan.md` 11.
- **Desenho do T4.3 entregue** (`ce7277d`, `dc8e693`; 11.5): M1 (toda escrita de upload marca o destino, depois da permissão) e M2
  (barreira `TRANSFER` → `TRANSFER` no começo do `upload_cmdbuf`). Conferência do planejador e quatro pontos em 11.5.10.
- **Desenho do T4.3 aprovado com ajustes** (11.5.11, `2d4d7e7`): gate do worker, rearmado em `AllocateWorkerCommandBuffer`
  (conferido: `vk_scheduler.cpp:55`, `:352-354`, `:366-381`; o tick anda antes do envio, `:388-390`); marcar também as cópias
  reordenadas; H1-b no T4.3b; A/B de triagem e, para o aceite, repetição alternada no FE e no Bananza.
- **T4.3 implementado** (codador, no `claude/clever-mendel-4lufru`; rebase do planejador sobre `6cbaad3`, sem conflito): `57dc3b1`
  (M1), `9a78d27` (testes de M1), `482f6f6` (M2), `dd06272` (testes de M2), `7dcc7d0` (docs, 11.6), `d39cc27` (handoff). 87 casos,
  nenhum `[!shouldfail]`; 39 mutações. O planejador leu a produção: só o worker executa os chunks (`vk_scheduler.cpp:344`), o gate é
  rearmado em `AllocateWorkerCommandBuffer`, e o `MarkUsage` do OpenGL é vazio (`gl_buffer_cache.h:37`).
- **Revisor aprovou o diff do T4.3** (11.7). **A/B válido** (FE e Bananza, duas rodadas alternadas por braço): sem regressão demonstrada;
  tempo da trás por draw −1,5% no FE e −2,9% no Bananza, fração reordenada menor como previsto (`history/planner-2026-11.md`, antes da seção 5).
- **Marco do T4.3 vencido (2026-11-07):** `tests.exe "[upload-reorder]"` no MSVC (usuário, `61c20f6`): 87 casos, 6131 asserções,
  todos passam, igual à nuvem. Correção de compilação no MSVC: `61c20f6` (C5233 numa captura usada só por uma mutação). Revisor
  aprovou (11.7), A/B sem regressão demonstrada. O `main` avançou até o `dev`, sem merge.
- **Em curso: L4 mínima** (escolha do usuário). Pedido de desenho ao codador em `docs/l4-policy-design.md`.
- **CI Linux:** `ce2bac0` instala o Git antes do checkout (`history/reviewer-2026-11.md` 8). Falta a revisão do diff e uma execução
  do CI (`workflow_dispatch` ou o próximo marco).
- **Desenho da L4 entregue** (`82ef726`, `l4-policy-design.md` 5): onda 1 com `held_write_grain` e `held_write_merge`. Conferência do
  planejador e quatro pontos em 5.13 (o principal é a camada: o tipo e o resolvedor do grão estão no `core`).
- **Desenho da L4 aprovado com ajustes** (5.14, `fb3182f`): máquina em `common/policy.h`, registro e `Session()` em
  `core/policy_registry.h`, tipos do grão numa folha `core/held_write_policy.h`; D1 aceito; D2 (captura comum) declarado; A/B de um par
  no FE. `ce2bac0` aprovado no diff; o usuário prefere não disparar o CI Linux agora (o próximo marco o roda).
- **L4 onda 1 implementada** (codador, `claude/l4-wave1`; rebase do planejador sobre `12c3db1`, sem conflito): `16e9b16` (máquina,
  folha, registro, testes), `906fdcd` (grão), `fe42285` (junção, D1, D2), `2a3d17b` (anúncio e `.info`), `5a457cc` (docs, 5.15),
  `91c3e41` (handoff). 38 casos por execução, 35 mutações. O planejador leu os adaptadores (`gpu.cpp`, `held_write_merge.h`,
  `vibeden.ps1`) e conferiu as APIs de `Settings` usadas. Ponto ao revisor: `Session()` lança `std::logic_error` em erro de metadados.
- **Próximo passo:** revisor do diff; em paralelo, MSVC com `tests`, validação de 5.10 e A/B FE (`e4b5fd4` contra o `dev`).
  decisão 2). Esse é o marco que libera o `main`. Investigar à parte o ownership de `Composite`/scheduler; a variante de H2a na mesma submissão continua
  hipótese, não retirada nem reproduzida. O T4.2 não resolve essa possível corrida nem H1/H2/H3.

## 2. Leitura para continuar

`AGENTS.md`; este arquivo; a linha da tarefa em `AGENTS.md` 9.

## 3. Lote 2: validado (2026-11-07, usuário; build `80a3076`; FE)

- `diag`: `[ListDiag] ligado: sessao=1 partes=pop,blk` em Info, depois da linha `held_write_grain`; no fim,
  `sessao 1: resumo exato (quiescente)`.
- `diagbad`: `[ListDiag] ERRO de configuracao (sessao 1): ... nome desconhecido 'bogus' ... -> diagnostico NAO ligado` em
  Error; nenhuma outra linha `[ListDiag]`.
- `blkcmp` em duas partidas no mesmo processo:
  - sessões 1 e 2, cada uma com a própria linha `ligado`, o próprio CSV de quadros (`_s1`, `_s2`) e
    `resumo exato (quiescente)`;
  - conservação com resíduo 0 nas duas;
  - a sessão 2 começa com os contadores do zero (`notice_applied=695` no primeiro relatório), sem herdar os da 1.
- Consequência: saiu do `AGENTS.md` 7 a regra de reiniciar o emulador entre rodadas com diagnóstico.

## 4. Próximos passos, em ordem

1. T4.2: teste de integração do rastreador com a reordenação (`MarkUsage` → `CanReorderUpload` → submissão → reset),
   `t4-coherence-fix-plan.md` 10. Se uma hipótese se confirmar, o conserto é um item de contrato próprio, antes da L4.
2. L4 mínima (`architecture-plan.md` 5.1), começando por `held_write_grain`.
3. Desempenho do FE: o limite é a thread de trás (seção 6). Candidatos em `future-optimizations-plan.md` 9 (Lichii #412).
4. Itens de contrato abertos (seção 7): 7.5 (oclusão), A (download antigo sobre escrita mais nova), 7.7.
5. Opcional, a pedido do usuário: Ocarina of Time (`WaitIfEqual64`, classe de contrato).

## 5. Decisões vigentes

| Decisão | Evidência | O que a derrubaria | Fonte |
| --- | --- | --- | --- |
| Grão segurado de 4 B como padrão; 64 B por `EDEN_DIRTY_GRAIN=64` | FE −0,3% em draws/s; tempo da trás por draw: FE +0,2%, Bananza +1,6%, Pokopia +1,1%; FPS igual; `blkcmp` a 4 B sem faixa em risco nos dois jogos | perda acima de 5% num jogo; perda de bytes a 4 B | `history/planner-2026-11.md` 4.1 |
| O 4 B é mitigação, não coerência exata | G abaixo de 4 B ou desalinhado continua; `blkcmp` amostra 1/8 e tem `notice_overflow` alto | — | `t4-coherence-fix-plan.md` 4.1 |
| Para levar o padrão além do `dev` com afirmação de custo no Bananza, falta um método que resolva 5% em draws/s | variação de 4,7% a 15,7% entre rodadas iguais | o tempo por draw já resolve a trás; falta o custo do escritor | idem |
| D1, T4.0, T4.1 sempre ligados | correções de bug e UB; harness; A/B | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | solução genérica | `history/planner-2026-11.md`, Anexo A 7.4 |
| Medir em `Release`, nos dois braços | `RelWithDebInfo` fica fora das opções do projeto (`/Ob1`, link incremental) e usa outro `sirit` | — | `src/CMakeLists.txt:139-148`, `CMakeLists.txt:235` |
| Fluxo por efeito da mudança e lotes | acordo com usuário e revisor | — | `AGENTS.md` 2 |

## 6. Fatos medidos que orientam o trabalho

- **FE é limitado pela thread de trás, não pela GPU:**
  - 5700X com RTX: 10,85 µs por draw e 20,5 FPS;
  - 5800X3D com RX 9070 XT: 10,36 µs e 21,5 FPS. A GPU muito mais forte rendeu os mesmos 5% da CPU;
  - nos dois, a trás fica ~83% ocupada, então ~17% do tempo é espera;
  - o quadro custa `draws por quadro × tempo por draw ÷ busy`.
- O CSV de quadros bate com a contagem de `queued for display` do log, com diferença de até 0,01 FPS.
- O `semtitulo` no CSV vem de carregar o jogo pelo arquivo `main`, que não tem NACP (`Failed to read title for ROM!`,
  `core.cpp:366`). O ID aparece em `Loading ... program (<id>)`.

## 7. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| Estudo Lichii/Ocarina: mecanismos de boot, MME, task/mesh, gráficos e desempenho comparados com código local; sem port | kernel/MME em itens próprios; task/mesh precisa de desenho estrutural; otimizações conforme critérios locais. Não importar agregadores nem ganhos relatados | `ocarina-lichii-adaptation-study.md` |
| Auditoria código/plano para Ocarina e desempenho: ABI de `WaitIfEqual64`, falhas apagadas/métricas de tentativas, progresso dos canais estacionados, queries, coerência, lifetime de descritores e fronteiras L4 | critérios locais antes dos respectivos itens; o travamento de publicação é hipótese sem reprodução. Não ampliar o marco atual nem bloquear otimizações locais por todos os problemas | `implementation-plan-audit.md` A1–A7 e tabela de sequência |
| `Composite` fora da thread que grava (ação de syncpoint; `native_video_decoder.cpp:129`, `cdma_pusher.cpp:111`): `Flush` sem trava e `TickFrame` intercalando com a gravação | hipótese, a verificar por leitura | `t4-coherence-fix-plan.md` 10.5.12 |
| Resíduo do T4.3: escritas de sombreador (storage) de submissões anteriores protegidas só pela marca e pelo `IsFree`, sem dependência de memória | hipótese declarada; fora de M1/M2 | `t4-coherence-fix-plan.md` 11.5.1 |
| H1-b: clientes de `ObtainCPUBuffer` escrevem pela GPU sem marca | proposta de item T4.3b | `t4-coherence-fix-plan.md` 11.5.5 |
| H1, H2a, H2b, H3: escritas sobre os mesmos bytes sem dependência entre o `upload_cmdbuf` e o cmdbuf principal, entre submissões e entre uploads reordenados; se o T4.1 aumentou a exposição | hipóteses; o T4.2 decide | `t4-coherence-fix-plan.md` 10.3 |
| 7.5: contador de oclusão zerado a cada submissão (o Frizti tem `e44ee5c7`) | contrato, próximo | `gpu-contract-inventory.md` 7.5 |
| A: download antigo sobre escrita pendente (o Lichii tem `f06e901a`) | contrato | `t4-coherence-fix-plan.md` 2 |
| 7.7: downloads lidos sem invalidar memória não coerente | localizada | `gpu-contract-inventory.md` 7.7 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl` (`gpu.cpp:357-369`); a GPU é destruída antes do `Host1x` (`core.cpp:458-459`) | latente, hipótese de uso depois da destruição | `frame-stats-design.md` 8.4 |
| O log descarta em silêncio o que chega antes de `Log::Initialize` (`logging.cpp:427`); `CreateEdenPaths` (`qt_common.cpp:219`) pode perder erros | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B: as trocas de transformação são contadas (`guard`), não medidas em tempo | medição | `history/planner-2026-11.md` 4.1 |
| G residual: escritas menores que 4 B ou desalinhadas | declarado | `t4-coherence-fix-plan.md` 4.1 |
| Pasta de save `0000000000000000` modificada em 07/11 00:41: um jogo pode ter gravado com ID zero | hipótese, olhar se repetir | — |
| Quatro commits de renome aprovados no diff. R1 deixou de bloquear: usuário dispensou compatibilidade com instalações antigas; aceite é instalação nova e modo portátil. C1: explicação da herança CMake imprecisa, não bloqueante | manter `PRODUCT_NAME`; validar instalação nova/portátil no Windows, sem migração. Main segue parado até o marco do T4.2, revisão do diff e build/A-B | `history/reviewer-2026-11.md` 1 |
| CI em `Release` (`51dbf40`) não rodou: só roda em `main` ou por `workflow_dispatch` | validar quando houver publicação | `history/planner-2026-11.md` 4.3 |
| Carregamento longo do Pokopia (~66 s até a cena) | não investigado, a pedido do usuário | `history/planner-2026-11.md` 4.1 |
| `gpu_accuracy: High` no Bananza: split desligado, travadas de até 1,3 s, triângulos pretos | observação, sem investigação | idem |

## 8. Retirado (recente; o resto em `history/planner-2026-11.md` 8)

| Conclusão | Por que caiu |
| --- | --- |
| "O grão de 4 B custa −6,9% no FE" | não se repetiu em rodadas alternadas (−0,3%) |
| "O 4 B piora p99 e 1% low no Bananza" | rodadas curtas; nas longas, iguais |
| "O `semtitulo` vem da ordem de encerramento" | vem de carregar pelo `main`, sem NACP |
| "O `PerfStats` não é alimentado no FE" | o compositor chama `EndSystemFrame` (`nvdisp_disp0.cpp:104`) |
| "A contaminação entre sessões do diagnóstico é impossível por construção" | `gpu.cpp:192-195` chamava `State()` três vezes; resolvido pelo vínculo de sessão |

## 9. Armadilhas

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores (`E:\GitRepos\vibeden-tools`), para sobreviver a um checkout.
- Perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1` do usuário.
- A primeira partida de uma build nova, ou num PC novo, compila shaders: compare a segunda.

## 10. Como verificar

`AGENTS.md` 6. Esperado hoje no harness do list-diag: 135 casos, 132 passam e 3 `[!shouldfail]`, em cada um dos 10 `run`.
