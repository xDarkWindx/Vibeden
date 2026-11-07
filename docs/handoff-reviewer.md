# Handoff do revisor

## 0. Cabeçalho

- Papel: revisor. Escrito em 2026-11-07 sobre `f2d6e11` de `xDarkWindx/Vibeden`; revisão só documental no `dev`.

## 1. Estado

- Revisados o desenho T4.2 (`a217bc8`, `dc6b607`) e a conferência do planejador (`f2d6e11`).
- Desenho aprovado com ajustes obrigatórios em `docs/t4-coherence-fix-plan.md` **10.5.13**; essa seção prevalece
  sobre as propostas de 10.5. Nenhuma implementação, compilação, mutação ou medição nesta revisão.
- Próximo passo: prompt de implementação incorporando 10.5.13, depois revisão do diff e validação do usuário.

## 2. Leitura para continuar

`AGENTS.md`; este handoff; `t4-coherence-fix-plan.md` 10.5, especialmente 10.5.12 e 10.5.13.

## 3. Decisões e pendências

- Os quatro pontos do planejador e as três perguntas do codador estão decididos em 10.5.13.
- Exigir receitas de emissão usadas na produção, não só tabelas do detector; oráculos independentes e autotestes
  de dependências de execução/memória. A gravação Vulkan real continua com limite de leitura/build declarado.
- `Composite`/scheduler: ownership ainda aberto; H2a na mesma submissão permanece hipótese. H1/H2/H3 não corrigidos.
- Build Windows e A/B da extração pendentes. Contagem 28/5 era estimativa anterior aos ajustes.

## 4. Verificação desta entrega

Leitura independente dos caminhos citados em 10.5.13 e das regras de sincronização/validade do Vulkan vinculadas
ali; `git diff --check`. Nenhum harness rodado: somente documentação foi alterada. Para a implementação, os
harnesses, mutações, contagens e limites exigidos estão no critério de entrega de 10.5.13.
