# Handoff do revisor

Estado atual e ponteiros. O registro de cada revisão (evidências, sondagens, contagens) está em
`docs/history/reviewer-2026-11.md`; o handoff anterior, completo, na seção 12 dele.

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-07 após revisar o retorno sobre `108a060`; parecer em `c1ad725`.

## 1. Estado

- **Rumo após L4 e ideias de CPU:** revisão de `architecture-plan.md` 5.2 concluída em `637f0d8`. Direção aceita
  com ajustes, sem liberar implementação da reescrita: A3/A4 juntos num consumidor real; pacote de draw na mesma
  thread antes de concorrência; A5 e servidor completo A6 opcionais. Evidências, critérios e ordem em 5.2.1–5.2.2.
  Só docs, código conferido por leitura, `git diff --check` limpo; sem harness, jogo, MSVC ou medição nova.
- **L4 onda 1:** produção, R1/R2 e C4388 aceitos (5.16/5.19). `7fc2d7f` calibra o protocolo corretamente;
  reproduzidos 10/10 controles, baseline 0/40, 35/35 mutações/182 derrubadas com listas idênticas, e harness
  6 × 38/304 + 15 processos + D2. Windows: perfis, A/B e MSVC concluídos pelo usuário (5.17).
- **R3 bloqueia a aprovação do pacote atual:** `812bbe5`, ação `tests` do PowerShell, imprime/salva a falha mas
  retorna 0 ao processo chamador. Reproduzido com testes em 42/2 e cenário em 3 no PowerShell 7.5.4 Linux,
  script completo e comandos externos de controle; 5.1 só lido. Corrigir propagação depois do log/restauração
  (5.19; histórico 14). Sem nova rodada de jogo/A/B nem reabertura da produção por esse retorno.
- **Desenho da L4** aprovado com ajustes (`fb3182f`, contrato em 5.14).
- **CI Linux:** `ce2bac0` aprovado no diff (histórico 10); falta ler a execução real (`12c3db1` acrescentou o xvfb).
- **Pareceres vigentes de itens fechados:** T4.3 `t4-coherence-fix-plan.md` 11.7 (desenho 11.5.11); T4.2 10.7 e 10.9
  (desenho 10.5.13); renome no histórico 1 (aceite: instalação nova e modo portátil; C1 não bloqueia).
- **Documentos do revisor em vigor:** `implementation-plan-audit.md` (A1–A7 e a tabela de critérios),
  `ocarina-lichii-adaptation-study.md`, `model-selection.md`.

## 2. Leitura para continuar

`AGENTS.md`; este handoff; `l4-policy-design.md` 5.19 (R3), 5.14/5.16 e 5.17 (validação Windows concluída);
`model-selection.md` para a sugestão de modelo/esforço.
Para kernel, Ocarina ou otimização nova: `implementation-plan-audit.md` e `architecture-plan.md` 2.3.
Para o roteiro após L4: `architecture-plan.md` 5.2.1–5.2.2 (inclui sugestão de modelo/esforço por tipo de entrega).

## 3. Próximo passo

Corrigir R3 de `Invoke-Tests` (5.19): salvar log/restaurar ambiente e propagar falha ao chamador, preservando
o menu. Conferir sucesso, teste falho/seleção vazia e cenário falho; trazer o delta para revisão. Não repetir
as 35 mutações nem o jogo por esse ajuste no wrapper. R1/R2 encerrados, validações Windows concluídas.
Não promover o pacote atual ao `main` enquanto a ferramenta retorna sucesso externo em falha.
O planejador pode especificar os ensaios isolados de LTO/afinidade e o novo perfil sem esperar esse marco; preservar
o A/B próprio da L4. Os desenhos de suspensão, A3/A4, HLE e batching ainda precisam fechar suas decisões locais.

## 4. Decisões que valem para as próximas revisões

- R1/R2 da L4 encerrados. O bloqueio atual R3 é propagação de falha da ação nova; não invalida o sucesso
  Windows 38/304 nem exige novo A/B. O `main` fica parado até aprovar esse delta delimitado.
- `Composite`/scheduler: ownership aberto; H2a na mesma submissão continua hipótese. Qualquer mudança no dono do
  scheduler passa por esse item antes.
- Exigir receitas de emissão usadas na produção, oráculos independentes e autotestes das dependências; a gravação
  Vulkan real continua com limite de leitura e build declarado.
- Uma rodada por braço é triagem; aceite pede repetição alternada quando o resultado decide algo.
- O legado é referência diferencial, não prova de correção; capturas que mudam sincronização têm classe de contrato.
- `OnCPUWrite` também muda rastreio; bitmap não retira sozinho seu lock. Os 80% antigos de macro no ring incluem
  draws; não estimar ganho de HLE por esse total. Premissas retiradas registradas em `architecture-plan.md` 5.2.2.
