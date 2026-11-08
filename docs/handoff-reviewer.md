# Handoff do revisor

Estado atual e ponteiros. O registro de cada revisão (evidências, sondagens, contagens) está em
`docs/history/reviewer-2026-11.md`; o handoff anterior, completo, na seção 12 dele.

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-08 após revisão do rascunho A3/A4 seção 13 sobre `f4672da`; parecer em `d8c184b`.

## 1. Estado

- **A3/A4 seção 13 revisto, contrato/rodada única: ajustar antes do fechamento.** Parecer em
  `gpu-produced-data-plan.md` **13.12**, `d8c184b`; rascunho 13.1–13.11 (`44b3cf7`).
  **[B1]** observar payload NI no ring não cobre todos os consumidores do split 2: FrontCallMultiMethod
  pode consumir parâmetros na frente sem NI original no ring, ou ler o span antes da cópia posterior.
  Fechar evidência por rota real ou indisponibilidade explícita, sem outra releitura nem mudar execução.
  Teste precisa alcançar FrontRunsMacros reais e a mudança do span entre os consumidores.
- **Respostas 13.11 / [D]:** corte limitado e captura síncrona aceitos como diagnóstico histórico;
  submit/queries perturbados explicitamente. Mapa por MemoryManager compartilhado entre views,
  identidade válida também até a comparação, pin por alocação e quarentena contando como ocupação.
  Não achei mutador público adicional de tabelas nem liberação que exija outro mecanismo no recorte.
  Composite condicional e AMG/dependência limitados aceitos, sem promessa de exatidão/saúde do guest.
  Fechar bytes pinados/metadados por canal, custo desligado de GC/DeleteBuffer e alcance cooperativo
  dos 250 ms inclusive sem split. Nenhuma implementação liberada pelo rascunho/parecer.
- **Verificação A3/A4:** só leitura. Suspeita de desvio FrontRunsMacros motivou aprofundar as rotas NI;
  B1 tem arquivo:linha em 13.12. Sem harness/mutante/sonda/build/MSVC/jogo/A/B ou consulta externa.
  Linha append-only no validation-log; diff check limpo. Próximo é fechamento pelo planejador conforme
  AGENTS 2, retorno antes de codar só pelos gatilhos de delta, sem segunda rodada geral.

- **7.5.1 revisto, classe contrato/rodada única: ajustar antes do fechamento.** Parecer em
  `gpu-contract-inventory.md` **7.5.2**, `4f99695`. Direção reset de submissão → pausa aceita,
  mecanismo ainda não fechado. **[B1]** soma multibanco/ordem após reciclagem, scan de 2048 e recursos
  da query longa; **[B2]** checkpoints, cauda posterior ao report e carry CPU/GPU, inclusive ramo
  Qualcomm/ARM/Turnip. Ambos juntos no parecer, com arquivo:linha e contraexemplos por leitura.
- **Q1–Q4 podem mudar o mecanismo: codador investiga antes do fechamento**, sem implementar a troca
  pelo rascunho nem depender de terminar A3/A4. Q1/Q2 têm lacunas concretas na contabilidade; Q3 pode
  exigir outra retenção/fronteira de consumo (sem UAF constatado); Q4 pula scan/replicação/amend/abandono.
  Planejador confere a investigação e fecha conforme AGENTS 2; retorno antes de codar só nos gatilhos.
  **[D]** manter dono/ordem de Pop e callbacks, precisão por nível, teste usado pela produção e oráculo
  de valor no Windows; diagnóstico só de cruzamentos/visual não demonstra soma. Limites e interferência
  do diagnóstico declarados em 7.5.2.
- **Verificação desta rodada: só leitura**, por pedido do usuário. Sem compilação, harness, sonda,
  mutantes, jogo, MSVC ou A/B; streamer Vulkan não compila na nuvem. Diff check limpo, só docs.
  Linha append-only em `history/validation-log.md`.

- **Deltas T1-B1/G3 aprovados, sem [B] novo:** `cae1b51`, `99cfb8e`, `b194d47`, relato `18849a3`.
  Parecer `test-suite-health.md` **T1.6**, `e574c9e`; fechamento **T1.4** (`21c1f7b`).
  **T1-B1 encerrado:** make/-MMD, remoção de restos e falha de compile propagada, runner constrói antes.
  **G3-B1/B2 encerrados:** descriptor local, mesmas transições, sem poda, teto de entradas com erro antes
  de criar/ler/liberar a requisição recusada; posse existente mantida. Os bloqueantes anteriores e o
  rascunho substituído permanecem em T1.3/T1.2, não são pendências atuais de código.
- **[D] de T1.6:** wrapper preliminar saía 1 em erro; correção posterior registrada como `02abcbc`
  no validation-log (não reavaliada nesta rodada, restrita a 7.5).
  Recusa de QMD encadeado não desfaz efeitos dos anteriores; teste/relato explicitam o escopo.
  32 MiB MSVC é estimativa, não limite de bytes comprovado; a sonda diferencial é só relatada.
  Ligação IR continua parcial; SIGSEGV/UDP seguem com os limites já registrados em T1.3.
- **Verificação:** O2 superficial do arquivo puro native_semaphore: **12 casos/8865 asserções**, sem
  avisos; quatro padrões únicos. Sonda isolada confirmou status 1 do wrapper quando o build retorna 2.
  Sem repetir IR completo, mutantes/sanitizers/diferencial; kepler_compute.cpp só lido.
  Na revisão T1.6 pendiam Windows/A/B; registros posteriores no validation-log apontam T1.8/T1.9:
  A/B FE alternado contra **21c1f7b**, 0 history limit; suíte 772 casos/769 passam/3 shouldfail,
  marco avançado pelo planejador. Esses logs/resultados não foram reanalisados nesta tarefa. UDP
  continua pendência separada. Parecer T1.6 preservado; não reabrir T1/G3 na investigação 7.5.

- **S1 [B1] encerrado:** `29f34a6` aprovado no delta, S1.4 conferido; parecer S1.5 (`dc97953`).
  Só S32 INC/DEC volta a ser rejeitado; U32 e F32 inalterados. Padrões accept-any-type/f32-any-operation
  mantêm o efeito; mutante novo cobre a restrição S32. O2 superficial [red-type]: 3 casos/61 asserções,
  passa. Mutantes/sanitizers não repetidos sem suspeita; relato 0/3 e seis kills conferido por leitura.
  Sem MSVC/jogo/A/B naquela revisão. Windows posterior registrado pelo planejador na subseção
  “S1.5 Validação no Windows” (9ca9341: MSVC 3/61, FE 200 s sem rejeição, limites visuais/shader
  declarados); zip não reanalisado nesta rodada. Suíte completa agora é T1; S2 legado permanece separado.
  Registro append-only em history/validation-log.md.

- **7.8 diagnóstico aprovado por leitura, sem [B]** (`16681b8`, `54dc270`, `ebbc726`): inventário 7.8.4,
  registro append-only em `history/validation-log.md`. Captura das fences por valor/span e log no ~Impl
  conferidos; encerramento normal une GPU e fecha serviços antes do reset. Windows 7.8.3 já registra build
  e zeros nas cenas, mas não exercitou warning/resumo de divergência; zip não reanalisado nesta revisão.
  **[D]** tokens/caminho não provam corrida: troca do split/handoff podem dar falso positivo.
  **[D]** RecordOwner também ocorre por draw: corrigir “fora do caminho de draw” e observar custo na próxima
  medição conjunta, sem rodada exclusiva nova. **[D]** runner staging preservado na extração para header_mutants:
  tabela/exercise conferidos por AST, classificador intacto. Não repetidos harnesses por ausência de suspeita
  concreta, conforme Quando testar; relato 51/4429 e mutações conferido por leitura. Sem sondagem executável.
  Docs posteriores aa9b2ad/501be05 preservados naquela revisão; S1 tem parecer posterior acima.

- **Diff 544c4fd..3d11fe6 revisto em rodada única:** inventário **7.7.7**, histórico 18.
  **B1 retirado como bloqueante** na contestação (7.7.9, `5fcd9bc`): `37ef65a` aceito quanto a B1,
  com lifetime síncrono condicionado ao ownership serial quando Composite roda na thread da GPU.
  Não achei janela TickFrame entre Finish e última leitura nessa condição. Os callbacks fora dela
  continuam [D] no item “Dono do Composite”, diagnóstico primeiro, conforme 7.7.8; risco preexistente,
  sem ampliação pelo descritor. Não é garantia global nem conserto do dono; B1 original preservado como retirado.
  **[B2] Encerrado** no delta `03a8162`/`d61c333` (7.7.10, `197f981`): classificador comum idêntico
  por AST ao da L4; throw puro recusado com saída 2. Controles 10/10; L4 baseline 0/40, 35/35 mutações,
  182 combinações e listas ordenadas idênticas ao histórico; staging controle 0/12, sete mutações por
  asserção (1,5,2,3,5,2,2 casos). GCC 14.2.0/Catch2 3.8.1 fixed42. Sem revisão do resto de 7.7 ou B1.
  **[D1] `3d11fe6`:** relato/contagens conferidos; restrição de lifetime resolvida documentalmente em 7.7.9. Demais pontos do descritor fiéis por leitura; sem reabrir mecanismo fora de AGENTS 2.
- **Execução independente:** FrameStats O2/TSan/ASan+UBSan, **45/4390** em cada; mutantes reais
  sete derrubados por asserção (1,5,2,3,5,2,2 casos), controle 0/12. Windows gates em 7.7.7 [D3]:
  build, linhas FE/Pokopia e A/B contra a625ee8^; [invalidate] Windows 9 casos (12 Linux, 3 mortes POSIX).
  Sem MSVC/jogo/A/B na nuvem. A2.1 mantém o aceite estático separado e não foi reaberta.
- **Rumo após L4 e ideias de CPU:** revisão de `architecture-plan.md` 5.2 concluída em `637f0d8`. Direção aceita
  com ajustes, sem liberar implementação da reescrita: A3/A4 juntos num consumidor real; pacote de draw na mesma
  thread antes de concorrência; A5 e servidor completo A6 opcionais. Evidências, critérios e ordem em 5.2.1–5.2.2.
  Só docs, código conferido por leitura, `git diff --check` limpo; sem harness, jogo, MSVC ou medição nova.
- **L4 onda 1:** produção, R1/R2 e C4388 aceitos (5.16/5.19). `7fc2d7f` calibra o protocolo corretamente;
  reproduzidos 10/10 controles, baseline 0/40, 35/35 mutações/182 derrubadas com listas idênticas, e harness
  6 × 38/304 + 15 processos + D2. Windows: perfis, A/B e MSVC concluídos pelo usuário (5.17).
- **R3 aprovado; marco L4 onda 1 vencido** (`l4-policy-design.md` 5.20; histórico 15). `2bd7419`:
  sucesso CLI 0; teste falho (42), seleção vazia (2) e cenário falho (3) saem 1. Log salvo,
  ambiente restaurado e menu chega à segunda iteração após falha, verificados em PowerShell 7.5.4 Linux
  com comandos de controle. 5.1 só lido; nenhum jogo/A/B repetido. Controle com script anterior falha
  na exigência de status 1. Usuário fará avanço do `main` e redução dos perfis; esta revisão só publica docs.
- **Desenho da L4** aprovado com ajustes (`fb3182f`, contrato em 5.14).
- **CI Linux:** `ce2bac0` aprovado no diff (histórico 10); falta ler a execução real (`12c3db1` acrescentou o xvfb).
- **Pareceres vigentes de itens fechados:** T4.3 `t4-coherence-fix-plan.md` 11.7 (desenho 11.5.11); T4.2 10.7 e 10.9
  (desenho 10.5.13); renome no histórico 1 (aceite: instalação nova e modo portátil; C1 não bloqueia).
- **Documentos do revisor em vigor:** `implementation-plan-audit.md` (A1–A7 e a tabela de critérios),
  `ocarina-lichii-adaptation-study.md`, `model-selection.md`.

## 2. Leitura para continuar

`AGENTS.md`; este handoff; `gpu-produced-data-plan.md` **13.1–13.12** para o fechamento A3/A4;
`gpu-contract-inventory.md` **7.8.3–7.8.4** (limite de Composite já aceito).
7.5, se voltar a ser a tarefa: `gpu-contract-inventory.md` **7.5, 7.5.1–7.5.2**;
`architecture-plan.md` 2.2 (extensões declaram dono, esperas, recursos, custo e teste).
T1, se voltar a ser a tarefa: `test-suite-health.md` T1.4–T1.6 (fechamento, relato e parecer), T1.8/T1.9 (Windows);
T1.3 apenas para origem dos achados e limites das entregas T1 anteriores;
`native-shader-gaps.md` S1.5 (parecer B1 e subseção Windows posterior), S1.1 (limites);
7.8 encerrada por leitura em `gpu-contract-inventory.md` 7.8.4.
`history/validation-log.md` para execuções e omissões. 7.7: B2 encerrado em 7.7.10, restrição aceita em 7.7.9.
L4 encerrada: `l4-policy-design.md` 5.20, 5.14/5.16 e 5.17 (validação Windows concluída);
Para kernel, Ocarina ou otimização nova: `implementation-plan-audit.md` e `architecture-plan.md` 2.3.
Para o roteiro após L4: `architecture-plan.md` 5.2.1–5.2.2.

## 3. Próximo passo

Planejador: conferir B1 e cada [D] de 13.12 e fechar A3/A4; incorporar ou descartar com evidência.
Não implementar pelo rascunho. Se contestar B1 ou introduzir mecanismo/dono/thread/contrato/escopo
não revisto, voltar só o delta antes de codar; fora disso, próxima revisão é do diff implementado.
Em paralelo permanece a investigação 7.5.2: codador responde Q1–Q4/B1/B2 antes de seu fechamento,
sem trocar reset por pausa pelo rascunho. Não misturar os escopos nem depender de terminar A3/A4.
Não reabrir A2.1, escolher outra implementação fora dos gatilhos nem pedir µs/draw com stats desligados.
Os desenhos de suspensão, A3/A4, HLE e batching ainda precisam fechar suas decisões locais.

## 4. Decisões que valem para as próximas revisões

- Desde 2026-11-08 (`AGENTS.md` 2): desenho de contrato em rodada única, achados rotulados [B]/[D], todos os
  bloqueantes juntos; volta só o delta nos gatilhos; sem recomendação de modelo/esforço (`model-selection.md` retirado).

- R1/R2/R3 encerrados; marco L4 onda 1 vencido (5.20). Validações Windows concluídas em 5.17 e
  mantidas; limites de coerência e orçamento medido continuam declarados.
- `Composite`/scheduler: ownership aberto; H2a na mesma submissão continua hipótese. Qualquer mudança no dono do
  scheduler passa por esse item antes.
- Exigir receitas de emissão usadas na produção, oráculos independentes e autotestes das dependências; a gravação
  Vulkan real continua com limite de leitura e build declarado.
- Uma rodada por braço é triagem; aceite pede repetição alternada quando o resultado decide algo.
- O legado é referência diferencial, não prova de correção; capturas que mudam sincronização têm classe de contrato.
- `OnCPUWrite` também muda rastreio; bitmap não retira sozinho seu lock. Os 80% antigos de macro no ring incluem
  draws; não estimar ganho de HLE por esse total. Premissas retiradas registradas em `architecture-plan.md` 5.2.2.
