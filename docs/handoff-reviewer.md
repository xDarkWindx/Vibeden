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

## 2. Leitura para continuar

`AGENTS.md`; este handoff; `history/reviewer-2026-11.md` 1 para o renome; `t4-coherence-fix-plan.md` 10.5,
especialmente 10.5.12 e 10.5.13, para o T4.2.
Para kernel/Ocarina ou otimização nova, ler `implementation-plan-audit.md`, especialmente a tabela de critérios.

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
