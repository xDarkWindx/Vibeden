# Handoff do revisor

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-07; diff L4 onda 1 revisto sobre `3166661`,
  parecer em `497b0d0`, no `dev`.

## 1. Estado

- **Diff L4: produção aceita por leitura; entrega completa pendente de R1/R2 (`497b0d0`):** revisados
  `16e9b16`, `906fdcd`, `fe42285`, `2a3d17b`, `5a457cc` sobre `3166661`. Parecer em
  `l4-policy-design.md` **5.16**, evidência em `history/reviewer-2026-11.md` **11**.
  Camadas, tabela 5.14.3, D1/D2, wrappers e textos compatíveis conferidos. `logic_error` de metadados
  aceito; static_assert estrutural é melhoria opcional, não gate desta onda. Configuração inválida do
  usuário não toma o caminho de erro de metadados da tabela atual. Nenhum defeito de produção encontrado.
  **R1:** teste D1 usa CHECK antes de indexar vetor que o mutante deixa vazio. **R2:** executor aceita
  SIGSEGV como sensibilidade normativa. Reproduzidos dois abortos reais e um controle sem CHECK/REQUIRE
  que `exercise()` também aceita. Exigir guarda fatal no teste e classificação que recuse fatal/sinal/
  exceção inesperada, seleção vazia e falha de ferramenta. Não remover o caso/mutações nem mudar produção.
  **Retorno delimitado sugerido:** Terra low/Standard; medium se classificação portátil exigir investigação.
  Depois repetir harness/35 mutações e revisar o delta. Produção pode ser compilada/medida em paralelo.
  Pai atual `12c3db1`; `e4b5fd4` é equivalente em produção (diff só CI). Só documentação nesta revisão.
- **Desenho L4 aprovado com ajustes obrigatórios (`fb3182f`):** `82ef726` e conferência `3431e35`;
  contrato vigente em `l4-policy-design.md` **5.14**, evidência em `history/reviewer-2026-11.md` **9**.
  Incorporado pela implementação; R1/R2 de 5.16 não exigem nova rodada de desenho.
  Máquina genérica em common; tipos/analisadores na folha `core/held_write_policy.h`; entradas/snapshot
  em `core/policy_registry.h`, sem incluir seus consumidores. Um enum de grão, um snapshot por processo.
  Aceitos transação por entrada, D1 estrito, grain-4 experimental, split/High fora e textos antigos mantidos
  nos cenários compatíveis. Erro de alias separado da origem efetiva; D2 declara captura de ambas no primeiro
  acesso a qualquer política. Exigir testes de wrappers/manager reais, duas TUs, subprocessos controlados
  e mutações de migração; somente parser/formatador não provam integração. Só documentação nesta revisão.
  **Codador sugerido para a implementação original:** Terra medium/Standard; alternativa Sonnet 5.5 medium. Escalar para Sol high/Standard
  ou Sonnet high se persistir falha isolada sem causa; mudança de mecanismo volta ao desenho. Critérios em
  `model-selection.md`; não houve troca/delegação automática ou benchmark novo.
- **CI Linux: diff `ce2bac0` aprovado (`fb3182f`):** instala Git antes de checkout/Trust com `pacman -Syu`;
  parse YAML, comparação estrutural com o pai e `bash -n` passaram. Bootstrap falha visivelmente se pacman
  falhar. Demais passos e Windows intactos; uma execução real contendo a correção segue pendente. Evidência
  em `history/reviewer-2026-11.md` **10**; não se alterou/disparou workflow nesta revisão.
  Diagnóstico original (`f708534`): execução `42391891651`, commit **`cdbe9e5` do T4.2**, não T4.3.
  Linux falhou antes da compilação: `git: command not found` (127), etapa Trust anterior à instalação de Git.
  Checkout caiu para arquivo pela API; conferir Git/`.git`, versão gerada e Build/Package no novo CI.
  Windows compilou/empacotou com sucesso; ZIP e símbolos publicados. `YUZU_TESTS=OFF`; não é validação
  do alvo `tests` nem do T4.3. Evidência e links da execução antiga em **8**.
- **Diff T4.3 aprovado (`cbaefbc`), sem correção de implementação exigida:** `57dc3b1`/`482f6f6` (produção),
  `9a78d27`/`dd06272` (testes/mutações), `7dcc7d0` (docs). Parecer vigente em `t4-coherence-fix-plan.md`
  **11.7**, evidência em `history/reviewer-2026-11.md` **7**. Só documentação alterada nesta revisão.
  Gate só do worker, único rearme em `AllocateWorkerCommandBuffer`; marcas de todos os destinos depois
  da permissão/registro. Capturas, máscaras e contador aceitos por leitura; integração MSVC pendente.
  Harness independente: 87/87 passam, sem tags, seis execuções; todas as 39 mutações compilam e seus
  conjuntos de falhas coincidem com o relatório. Três sondagens extras separam M1 de M2 sem guardas da nova
  marca. Corrigido texto de H2c: um par sem dependência por cenário em dois casos, não dois pares por cenário.
  **Estado posterior recebido (`ace0516`): marco T4.3 vencido**, conforme o planejador. MSVC/tests em
  `61c20f6`: 87 casos/6131 asserções passam; ajuste de captura no teste, produção igual. A/B FE+Bananza
  alternado recebido como válido/sem regressão demonstrada. Logs Windows/A-B não reanalisados nesta revisão;
  registro em `history/planner-2026-11.md`. `main` já avançou naquele marco, não foi movido nesta sessão.
- **Orientação de modelos incorporada (`0599690`):** `model-selection.md` guarda configuração do usuário,
  benchmarks datados/fontes e critérios. Após revisar o desenho, sugerir modelo/esforço com motivo e condição
  de escalada; o planejador inclui no prompt. Sem troca automática nem novo gate. Exceção documental de nomes
  autorizada pelo usuário, mantida a regra de atribuição fora de seleção operacional.
  Padrão informado: Sonnet 5.5 medium codando, Opus 5.5 high planejando e Sol 6.1 high revisando. Para T4.3,
  11.5.11 sugere Sonnet high temporariamente; Sol high/Standard é alternativa de cota. Não atribuir os erros
  anteriores a medium; nenhuma comparação local provou isso e nenhuma configuração foi alterada.
  **Esclarecimento incorporado (`a979594`):** escolher o mais barato capaz, inclusive Haiku/Terra em tarefa
  simples sem decisões e com verificação direta; maior capacidade para tarefa crítica e complexa. Sonnet
  medium não é piso. Recomendar redução de modelo/esforço quando couber, sem etapa nova nem troca automática.
- **Desenho T4.3 aprovado com ajustes obrigatórios:** `ce7277d`, `dc8e693` e conferência do planejador 11.5.10.
  Decisão vigente em `t4-coherence-fix-plan.md` **11.5.11**; registro em `history/reviewer-2026-11.md` **5**.
  M1 marca todos os destinos depois da permissão/registro. M2 é preguiçosa, com gate **só no worker**, reclamado
  ao executar a cópia e rearmado no novo cmdbuf real; não usar rearme no produtor nem tick como reserva de posição.
  H1-b fica em T4.3b; storage e corrida de `Composite` continuam fora. Sem implementação nesta revisão.
- **Marco T4.2 vencido conforme o planejador (`cdbe9e5`):** produção MSVC, filtro do usuário em `29259db`
  (65 casos, 60+5, 5594 asserções) e A/B FE válido registrados no handoff/histórico do planejador. Logs não
  reanalisados aqui. O `main` já avançou naquele marco; não foi movido nesta sessão. T4.3 tem marco próprio.
- Revisados o desenho T4.2 (`a217bc8`, `dc6b607`) e a conferência do planejador (`f2d6e11`).
- Desenho aprovado com ajustes obrigatórios em `docs/t4-coherence-fix-plan.md` **10.5.13**; essa seção prevalece
  sobre as propostas de 10.5. A revisão original do desenho não executou implementação, compilação ou medição.
- **Diff T4.2 revisto:** `ca91193`, `1d3f439`, `752eb30`, `8d8fa7e`, `b50131e`. Parecer em
  `t4-coherence-fix-plan.md` **10.7**, evidência em `history/reviewer-2026-11.md` **3**.
  Sequência de produção aceita por leitura **com `19a3237`**, receitas compartilhadas aceitas. Aceitas H1 como
  inversão e H2b restrito à adjacência neste scheduler. A recusa inicial por R1–R3 foi superada pela revisão abaixo.
- **R1–R3 resolvidos; delta aprovado:** `514437a` (harness), `1a5d957` (mutações), `8630d3e` (docs, 10.8).
  Decisão vigente em `t4-coherence-fix-plan.md` **10.9**, evidência em `history/reviewer-2026-11.md` **4**.
  Sem novo bloqueio de harness; produção/receitas/barreiras não mudaram. Só documentação mudou nesta revisão.
  Aceitos os limites: aleatório não tem leitor de payload não zero (há dirigido que lê 0xA1); as faixas/acessos
  de memória nas pontas da cadeia bastam pela regra Vulkan, mantendo válidos todos os elos de execução.
- `19a3237`, recebido durante a revisão, corrige falha de compilação relatada no MSVC: membro ordinário
  `UploadEnv::ImmediateUpload` era instanciado também para Vulkan, que não o tem. A leitura inicial não detectou
  esse bloqueio; membro template aceito por leitura e reprodução mínima antes/depois. Não aceitar `9249c16`
  isolado para compilar; incluir a correção no braço novo. MSVC do emulador não foi repetido nesta revisão.
- Revisados e aprovados no diff os quatro commits de renome: registro em `docs/history/reviewer-2026-11.md` 1.
  **R1 deixou de bloquear:** o usuário dispensou compatibilidade com instalações antigas; o aceite é instalação
  nova e modo portátil funcionando. Não reverter `PRODUCT_NAME` nem exigir migração. Validação Windows pendente.
  C1 é comentário impreciso sobre herança CMake, não bloqueante. Nenhum código de produção foi alterado.
- Próximo passo: corrigir **L4 R1/R2 de 5.16.4**, repetir harness/mutações e revisar o delta. Windows/`tests`,
  perfis/log real e A/B FE seguem pendentes, podendo correr em paralelo com produção igual. `.info` é
  auxiliar; copiar script para `vibeden-tools` ao atualizá-lo. Não liberar marco L4/main nesta revisão.
  CI precisa de execução própria, não de redesenho. Instalação nova/portátil continua o escopo do renome.
- Auditoria código/plano para Ocarina e desempenho concluída em `docs/implementation-plan-audit.md` (A1–A7).
  Confirmadas lacunas de ABI, estado de falha, contagem de tentativas, integração dos contratos, queries e
  fronteiras de política; A3 é hipótese de falta de progresso/publicação, ainda sem reprodução. Os critérios
  por tipo de mudança permitem itens locais sem esperar a correção de todos os problemas. Só documentação mudou.
- Pesquisa no repositório solicitado `zortos293/Lichii`, cabeça `nx2` fixada em `91d1aada`, comparada com `eb6327a`:
  `docs/ocarina-lichii-adaptation-study.md`. Sem port; leitura de diffs/hunks selecionados. Lacunas relevantes:
  task/mesh ausente, MME precisa ampliar também código decodificado/JIT, ABI64 com validação de overflow,
  gathers/ponteiros/bounds e publicação de queries. Partes já presentes não devem ser importadas de novo.
  A lista histórica de fontes não comprova ganho nem integração; PRs #175/#176 estavam fechados sem merge.
- Orientação do usuário incorporada em `48675b4`: `architecture-plan.md` **2.3**, estudo Lichii e plano de
  otimizações partem do comportamento exigido e de sua evidência, antes de escolher o mecanismo local.
  A implementação pode ser inteiramente diferente; uma solução semelhante é válida quando simples ou imposta
  pela plataforma, sem diferenças artificiais. Task/mesh exige semântica equivalente, não uma API host específica.

- **Segunda revisão (sobre `12bc06d`):** os documentos acima foram aprovados como registro e proposta
  (`history/reviewer-2026-11.md` 2). Ficam três correções de texto (A6 "já mostra"; comentário C1 no código; ressalva
  de A2 no `AGENTS.md` 7) e duas pendências do planejador (rotas no `AGENTS.md` 9; ratificar a tabela de gates).

## 2. Leitura para continuar

`AGENTS.md`; este handoff; `l4-policy-design.md` **5.16** para o parecer do diff e correções do harness,
**5.14** para o contrato. `t4-coherence-fix-plan.md` **11.7** é o aceite do diff T4.3.
`model-selection.md` para a sugestão de codador/esforço, a levar ao prompt; avaliar redução para o mais barato
capaz em tarefas simples e elevação para as críticas/complexas, sem transformar benchmark em garantia local.
`history/reviewer-2026-11.md` **11** registra o diff L4 e as sondagens, **9** seu desenho,
**10** o aceite do diff CI, **8** o diagnóstico;
**7** a reprodução do T4.3, **5** seu desenho; 1 para o renome, 4 e plano 10.9 para o aceite do T4.2.
Para kernel/Ocarina ou otimização nova, ler `implementation-plan-audit.md`, especialmente a tabela de critérios.
Para inspiração no Lichii, ler `ocarina-lichii-adaptation-study.md` (K1/K2, G1–G3, matriz de desempenho e sequência).
Aplicar `architecture-plan.md` 2.3 a cada adaptação: consumidor, requisito observável, evidência, solução local e
validação independente. Um patch externo não prova por si só necessidade do jogo, suficiência ou ganho local.

## 3. Decisões e pendências

- **L4 R1/R2 são bloqueios de validação, não de desenho ou mecanismo de produção.** As 35 mutações têm
  falhas normais, mas duas combinações abortam; o executor não pode considerar fatal como prova normativa.
  Corrigir e atualizar o relato. `logic_error` em erro do programa é aceito; não mascarar metadados inválidos
  com fallback. Windows de `gpu.cpp`, `core.cpp`, `back_thread_stats.cpp`, alvo tests e A/B não rodados aqui.
- L4: padrões preservados sob ambiente definido antes do processo; D1 altera o efeito dos aliases inválidos iniciados
  em `0`, D2 antecipa captura da junção ao primeiro acesso comum. Raw não é efetivo. Erro de entrada não
  substitui origem do modo selecionado. Sem presets/Settings/High/split/remoção do experimento nesta onda.
  Um par FE pode bastar para conclusão limitada, com equivalência e resolução; repetir por surpresa/ambiguidade.
  Mecanismo/consumidores exigem provas próprias, não apenas nomes/índices resolvidos. Detalhes em 5.14.
- Os quatro pontos e as três perguntas do T4.3 estão decididos em **11.5.11**: gate no worker, resíduo storage
  aberto, sem contador obrigatório de quebras de passada e uma rodada por braço só como triagem. Repetição
  alternada FE+Bananza recebida como concluída pelo planejador. H1-b fora; cópias reordenadas também marcadas.
- Exigir receitas de emissão usadas na produção, não só tabelas do detector; oráculos independentes e autotestes
  de dependências de execução/memória. A gravação Vulkan real continua com limite de leitura/build declarado.
- `Composite`/scheduler: ownership ainda aberto; H2a na mesma submissão permanece hipótese. Retirada a promessa
  do desenho de proteger qualquer intercalação. M1/M2 implementados e aprovados no diff, sob gravação serial
  válida; H1-b/T4.3b e storage de shader continuam fora do conserto. Nenhum efeito na GPU foi reproduzido aqui.
- H2c deve isolar M2 com conclusão/reset legítimos, upload novo elegível e nenhuma barreira intermediária
  que esconda a falta de begin. Alterar B para incluir TRANSFER não deve derrubar H2c já protegido por M2.
- B já existe: ampliar seu destino não adiciona chamada por cópia. A hipótese de M2 ser mais barata ainda
  precisa de medição. Caminho em ordem não equivale a passada efetivamente quebrada; transferências podem
  herdar espera de shaders e afetar trabalho posterior. Conferir também FPS/p99/1% low e workload.
- T4.3: pai = imediatamente anterior ao primeiro código do item, não `351b775`. M1/M2 em commits separados,
  nenhum intermediário como marco. Exigir MSVC com `YUZU_TESTS=ON`, alvo **`tests`**, filtro `[upload-reorder]`.
- Contagem vigente: **87 casos / nenhuma falha esperada**, confirmada independentemente; antes eram 65/5,
  a previsão 75/0 não era critério de aceite. `run.sh` aceita zero tags e preserva falha de listagem. Não
  remover as três do list-diag. Os cinco casos antigos não provam presença de M2: H2c o isola após reset
  legítimo. As mutações do ciclo do gate executam o modelo, não o scheduler Vulkan; ligação real lida.
  O aleatório tem esperados independentes do detector,
  confere os snapshots de leitura e exige uploads reais no ruído, mas seus leitores ainda só esperam zeros.
  Não anunciar cobertura aleatória de consumo de payload recém-publicado; o dirigido cobre leitura de 0xA1.
  A composição de faixas foi implementada por união, não reduzida a entrada não suportada.

## 4. Verificação desta entrega

**Diff L4 (`3166661`, `497b0d0`):** GCC 14.2.0/Catch2 3.8.1; seis execuções puras de 38 casos/304
asserções, quinze processos de 15 asserções e captura D2 de 16 passam. Mutador completo: controle 0/40,
35 compiladas, 1400 execuções; listas/182 combinações coincidem com o relato, mas 180 terminam normalmente
e duas em SIGSEGV após asserções (ignore-alias/permissive-merge, caso D1). Controle real sem CHECK/REQUIRE
também aceito pelo executor: prova de R2. Dez execuções list-diag: 135/132/3 em todas, sem sanitizer reports;
tentativa inicial sem Boost descartada, dependências locais preparadas e rodada completa posterior aprovada.
Oráculo congelado comparado por tokens com o pai; textos byte a byte na bateria. Sondagem de metadados:
inputs ruins retornam snapshot com problemas; default 9 em cópia lança antes de retornar. Sem alteração
de código na árvore, PowerShell, MSVC, jogo ou A/B; só docs, `git diff --check` passou. Histórico **11**.

**L4 e CI (`3431e35`, `fb3182f`):** leitura do desenho/conferência, tipos e resolvedores existentes,
consumidores, fronteiras, log/estatísticas e ferramentas. Decisões e requisitos de prova em 5.14; nenhum
registro/parser L4 implementado ou executado. CI: PyYAML confirma bootstrap antes de checkout/Trust, passos
restantes e Windows inalterados; `bash -n` passou. Sem execução de contêiner/pacman/CI, MSVC, jogo ou A/B.
Só documentação; `git diff --check` passou. Histórico **9/10** contém evidências e limites; registros abaixo
são de entregas anteriores.

**Aviso do CI (`f708534`):** API do GitHub consultada para execução, jobs, log Linux e artefatos. Causa
conferida contra `.github/workflows/build.yml`; sucesso Windows pertence a `cdbe9e5`. Sem workflow/código
alterado, disparo, repetição de job ou build local. Só documentação; `git diff --check` passou.

**Revisão do diff T4.3 (`179cc38`, `cbaefbc`):** seis execuções de `run.sh`, GCC 14.2.0/Catch2 3.8.1,
`-O2` e ASan+UBSan, sementes 1/11/12: 87 casos passam em cada, 6131/6231/6188 asserções por build; zero tags.
39 mutações executadas, todas compilam e derrubam casos; controle 0/87. Comparação automatizada dos nomes
de todas as falhas coincide exatamente com `history/coder-t43-mutants.md`. Três sondagens em cópia, sem
guardas da nova marca: controle 3 casos/30 asserções passam; sem M1, H1/H3 falham (2 casos/4 asserções);
sem begin, só H2c falha (1 caso/1 asserção). Não confundir bytes do executor serial com dependência válida.
Somente documentação commitada; `git diff --check` passou. Não compilados aqui `vk_scheduler.h/.cpp`,
`vk_buffer_cache.cpp`, `buffer_cache.h`, `back_thread_stats.cpp/.h`; `buffer_cache_base.h` intocado.
List-diag não repetido (seu harness não inclui o header mudado); rodada do codador é evidência recebida,
não cobertura nova de M1/M2. Sem jogo, MSVC ou A/B nesta revisão; marco pendente. Registros abaixo são
históricos, de entregas anteriores.

Seleção de modelos: registro da pesquisa já consultada em 2026-11-07 e da configuração informada pelo usuário,
checagem de consistência entre regra, template e sugestão do item. `git diff --check` passou. Só documentação;
sem novo benchmark, harness, build, chamada de implementação a outro modelo ou mudança de configuração.

T4.3: leitura do desenho, da conferência e dos caminhos reais de upload, gate/submissão, tick, clientes externos
e estatísticas; norma Vulkan consultada pelo snapshot fixado no plano. `git diff --check` passou. Nenhum código,
build, harness, mutante, jogo ou A/B executado nesta revisão de desenho. Só documentação mudou.

Revisão anterior do T4.2 corrigido: seis execuções do harness (GCC 14.2.0/Catch2 3.8.1), `-O2` e ASan+UBSan, sementes 1/11/12:
65 casos, 60 passam e 5 falham como esperado em cada execução. Tags isoladas: uma falha esperada cada.
Três contraexemplos originais repetidos em cópia do teste: **3 casos / 7 asserções passam**. Duas sondagens
extras de cadeia intermediária: **2 casos / 13 asserções passam**, incluindo retirada dos elos e ponta incorreta.
Quatro mutações novas compilam e derrubam 3/3/4/8 casos isolados; controle 0/65. As outras 17 mutações são
resultados do codador conferidos por leitura nesta rodada; list-diag não repetido (produção não mudou).
Resultados anteriores e reprodução mínima de `19a3237` no histórico 3. Não compilados os cinco arquivos de
produção nem o alvo integrado MSVC nesta nuvem. Execuções Windows e conclusão do marco recebidas depois por
documentação do planejador; não interpretar a verificação histórica como nova execução nesta sessão.

Renome: leitura independente, guarda lexical de 21 C++/headers e estrutural de oito `.ui`; dois projetos mínimos
de herança CMake, oito combinações de geração de opção GUI, dois modos do gerador SCM e expansão textual NSIS.
Resultados e limites em `history/reviewer-2026-11.md` 1. `git diff --check` passou. Sem build Windows ou execução
NSIS. Nenhum harness de coerência rodado; as exigências para implementar o T4.2 continuam em 10.5.13.

Auditoria de arquitetura: leitura dos caminhos citados em A1–A7 e comparação com os planos; consulta dos hunks de
arbitragem da referência externa identificada em A1. `git diff --check` passou. Nenhum jogo, build Windows ou
reprodução de travamento executado; não interpretar as hipóteses como defeitos medidos no Ocarina. Não houve port.

Pesquisa Lichii: histórico e patches selecionados por mecanismos, comparação estática e checagem documental.
Nenhum teste do fork ou jogo executado; números de desempenho/sintomas são relatos externos. A capacidade de
adaptação indicada não é aprovação dos diffs externos nem garantia de boot/renderização no Vibeden.
