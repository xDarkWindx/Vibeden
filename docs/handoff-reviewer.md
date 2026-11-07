# Handoff do revisor

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-07; diff T4.2 sobre `9249c16`, com adendo da correção `19a3237`, no `dev`.

## 1. Estado

- Revisados o desenho T4.2 (`a217bc8`, `dc6b607`) e a conferência do planejador (`f2d6e11`).
- Desenho aprovado com ajustes obrigatórios em `docs/t4-coherence-fix-plan.md` **10.5.13**; essa seção prevalece
  sobre as propostas de 10.5. A revisão original do desenho não executou implementação, compilação ou medição.
- **Diff T4.2 revisto:** `ca91193`, `1d3f439`, `752eb30`, `8d8fa7e`, `b50131e`. Parecer em
  `t4-coherence-fix-plan.md` **10.7**, evidência em `history/reviewer-2026-11.md` **3**.
  **Entrega ainda não aprovada:** R1 amplia escopo de memória com estágios implícitos; R2 classifica composição
  de faixas não suportada; R3 modela sujeira CPU por byte em vez de páginas, alterando o total do staging.
  Corrigir o harness; sequência de produção aceita por leitura **com `19a3237`**, receitas compartilhadas aceitas. Aceitas H1 como inversão e
  H2b restrito à adjacência neste scheduler. Não houve implementação de correção pelo revisor.
- `19a3237`, recebido durante a revisão, corrige falha de compilação relatada no MSVC: membro ordinário
  `UploadEnv::ImmediateUpload` era instanciado também para Vulkan, que não o tem. A leitura inicial não detectou
  esse bloqueio; membro template aceito por leitura e reprodução mínima antes/depois. Não aceitar `9249c16`
  isolado para compilar; incluir a correção no braço novo. MSVC do emulador não foi repetido nesta revisão.
- Revisados e aprovados no diff os quatro commits de renome: registro em `docs/history/reviewer-2026-11.md` 1.
  **R1 deixou de bloquear:** o usuário dispensou compatibilidade com instalações antigas; o aceite é instalação
  nova e modo portátil funcionando. Não reverter `PRODUCT_NAME` nem exigir migração. Validação Windows pendente.
  C1 é comentário impreciso sobre herança CMake, não bloqueante. Nenhum código de produção foi alterado.
- Próximo passo: corrigir R1–R3 do harness e revisar o delta. Depois build/A-B e validação Windows no escopo
  vigente (instalação nova/portátil). O `main` permanece parado conforme o usuário; esta revisão não fecha o marco.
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

`AGENTS.md`; este handoff; `history/reviewer-2026-11.md` 1 para o renome; `t4-coherence-fix-plan.md` **10.7** e
`history/reviewer-2026-11.md` **3** para o diff T4.2, mantendo 10.5.13 como decisão do desenho.
Para kernel/Ocarina ou otimização nova, ler `implementation-plan-audit.md`, especialmente a tabela de critérios.
Para inspiração no Lichii, ler `ocarina-lichii-adaptation-study.md` (K1/K2, G1–G3, matriz de desempenho e sequência).
Aplicar `architecture-plan.md` 2.3 a cada adaptação: consumidor, requisito observável, evidência, solução local e
validação independente. Um patch externo não prova por si só necessidade do jogo, suficiência ou ganho local.

## 3. Decisões e pendências

- Os quatro pontos do planejador e as três perguntas do codador estão decididos em 10.5.13.
- Exigir receitas de emissão usadas na produção, não só tabelas do detector; oráculos independentes e autotestes
  de dependências de execução/memória. A gravação Vulkan real continua com limite de leitura/build declarado.
- `Composite`/scheduler: ownership ainda aberto; H2a na mesma submissão permanece hipótese. H1/H2/H3 não corrigidos.
- Build Windows e A/B da extração pendentes. O pai imediato após o rebase é `351b775` (`ca91193^`), contra
  `752eb30` ou descendente identificado. Exigir `YUZU_TESTS=ON`, compilar **`tests`** e executar `[upload-reorder]`:
  o script Windows, por padrão, só seleciona `yuzu`/`yuzu-cmd`. MSVC do arquivo de teste ainda pendente.
- Contagem na árvore revista: **53/5**; recontar após as correções. O aleatório tem esperados independentes do
  detector, mas não confere snapshots de leituras e seu suposto upload de ruído não passa pelo filtro público.
  Ressalvas C1/C2 do histórico 3 não bloqueiam separadamente; não inflar as afirmações de cobertura/mutação.

## 4. Verificação desta entrega

T4.2: seis execuções do harness (GCC 14.2.0/Catch2 3.8.1), `-O2` e ASan+UBSan, sementes 1/11/12:
53 casos, 48 passam e 5 falham como esperado em cada execução. Tags isoladas: uma falha esperada cada.
Controle dos mutantes: 0/53; remover A, remover barreira final e trocar ordem compilam e derrubam 11/8/11 casos
isolados. Três contraexemplos normativos em cópia do teste compilam e falham, confirmando R1/R2; sondagem do
`WordManager` real confirma página inteira em R3. Outros 14 mutantes e 135 casos do list-diag são resultados do
codador conferidos por leitura, não repetidos nesta revisão. Não compilados os cinco arquivos de produção,
nem o alvo integrado MSVC; reprodução mínima de `19a3237` falha antes e compila/executa depois. Sem jogo,
driver ou A/B. Só documentação mudou; `main` parado.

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
