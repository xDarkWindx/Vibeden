# Handoff do revisor

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-07; última auditoria de código sobre `4e7a436` de `xDarkWindx/Vibeden`, no `dev`.

## 1. Estado

- Revisados o desenho T4.2 (`a217bc8`, `dc6b607`) e a conferência do planejador (`f2d6e11`).
- Desenho aprovado com ajustes obrigatórios em `docs/t4-coherence-fix-plan.md` **10.5.13**; essa seção prevalece
  sobre as propostas de 10.5. Nenhuma implementação, compilação, mutação ou medição nesta revisão.
- Revisados e aprovados no diff os quatro commits de renome: registro em `docs/history/reviewer-2026-11.md` 1.
  **R1 deixou de bloquear:** o usuário dispensou compatibilidade com instalações antigas; o aceite é instalação
  nova e modo portátil funcionando. Não reverter `PRODUCT_NAME` nem exigir migração. Validação Windows pendente.
  C1 é comentário impreciso sobre herança CMake, não bloqueante. Nenhum código de produção foi alterado.
- Próximo passo: aguardar a entrega do T4.2 para revisar seu diff. Depois build/A-B e validação Windows no escopo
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

`AGENTS.md`; este handoff; `history/reviewer-2026-11.md` 1 para o renome; `t4-coherence-fix-plan.md` 10.5,
especialmente 10.5.12 e 10.5.13, para o T4.2.
Para kernel/Ocarina ou otimização nova, ler `implementation-plan-audit.md`, especialmente a tabela de critérios.
Para inspiração no Lichii, ler `ocarina-lichii-adaptation-study.md` (K1/K2, G1–G3, matriz de desempenho e sequência).
Aplicar `architecture-plan.md` 2.3 a cada adaptação: consumidor, requisito observável, evidência, solução local e
validação independente. Um patch externo não prova por si só necessidade do jogo, suficiência ou ganho local.

## 3. Decisões e pendências

- Os quatro pontos do planejador e as três perguntas do codador estão decididos em 10.5.13.
- Exigir receitas de emissão usadas na produção, não só tabelas do detector; oráculos independentes e autotestes
  de dependências de execução/memória. A gravação Vulkan real continua com limite de leitura/build declarado.
- `Composite`/scheduler: ownership ainda aberto; H2a na mesma submissão permanece hipótese. H1/H2/H3 não corrigidos.
- Build Windows e A/B da extração pendentes. Contagem 28/5 era estimativa anterior aos ajustes.

## 4. Verificação desta entrega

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
