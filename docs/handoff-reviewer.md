# Handoff do revisor

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-07; desenho T4.3 revisto sobre `512a9a2`, com orientação de seleção
  de codador documentada sobre `55647e4`, no `dev`.

## 1. Estado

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
- Próximo passo: implementação do T4.3 mediante prompt ao codador, com 11.5.11 incorporada; depois revisão do
  diff, MSVC/testes e A/B FE+Bananza. Instalação nova/portátil continua sendo o escopo do renome; não exigir migração.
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

`AGENTS.md`; este handoff; `t4-coherence-fix-plan.md` **11.5.11** para o T4.3 (prevalece sobre 11.5).
`model-selection.md` para a sugestão de codador/esforço, a levar ao prompt; avaliar redução para o mais barato
capaz em tarefas simples e elevação para as críticas/complexas, sem transformar benchmark em garantia local.
`history/reviewer-2026-11.md` **5** registra a revisão; 1 para o renome, 4 e plano 10.9 para o aceite do T4.2.
Para kernel/Ocarina ou otimização nova, ler `implementation-plan-audit.md`, especialmente a tabela de critérios.
Para inspiração no Lichii, ler `ocarina-lichii-adaptation-study.md` (K1/K2, G1–G3, matriz de desempenho e sequência).
Aplicar `architecture-plan.md` 2.3 a cada adaptação: consumidor, requisito observável, evidência, solução local e
validação independente. Um patch externo não prova por si só necessidade do jogo, suficiência ou ganho local.

## 3. Decisões e pendências

- Os quatro pontos e as três perguntas do T4.3 estão decididos em **11.5.11**: gate no worker, resíduo storage
  aberto, sem contador obrigatório de quebras de passada e uma rodada por braço só como triagem. Completar
  repetição alternada no FE e Bananza para o aceite de custo. H1-b fora; cópias reordenadas também marcadas.
- Exigir receitas de emissão usadas na produção, não só tabelas do detector; oráculos independentes e autotestes
  de dependências de execução/memória. A gravação Vulkan real continua com limite de leitura/build declarado.
- `Composite`/scheduler: ownership ainda aberto; H2a na mesma submissão permanece hipótese. Retirada a promessa
  do desenho de proteger qualquer intercalação. M1/M2 ainda não implementados; H1/H2/H3 continuam no código.
- H2c deve isolar M2 com conclusão/reset legítimos, upload novo elegível e nenhuma barreira intermediária
  que esconda a falta de begin. Alterar B para incluir TRANSFER não deve derrubar H2c já protegido por M2.
- B já existe: ampliar seu destino não adiciona chamada por cópia. A hipótese de M2 ser mais barata ainda
  precisa de medição. Caminho em ordem não equivale a passada efetivamente quebrada; transferências podem
  herdar espera de shaders e afetar trabalho posterior. Conferir também FPS/p99/1% low e workload.
- T4.3: pai = imediatamente anterior ao primeiro código do item, não `351b775`. M1/M2 em commits separados,
  nenhum intermediário como marco. Exigir MSVC com `YUZU_TESTS=ON`, alvo **`tests`**, filtro `[upload-reorder]`.
- Contagem antes do conserto: **65 casos / 5 falhas esperadas**; cerca de 75/0 é só estimativa. Recontar após
  testes do gate no worker; script deve aceitar zero tags sem ocultar erro. Não remover as três do list-diag.
  O aleatório tem esperados independentes do detector,
  confere os snapshots de leitura e exige uploads reais no ruído, mas seus leitores ainda só esperam zeros.
  Não anunciar cobertura aleatória de consumo de payload recém-publicado; o dirigido cobre leitura de 0xA1.
  A composição de faixas foi implementada por união, não reduzida a entrada não suportada.

## 4. Verificação desta entrega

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
