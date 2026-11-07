# Handoff do revisor

Estado atual e ponteiros. O registro de cada revisão (evidências, sondagens, contagens) está em
`docs/history/reviewer-2026-11.md`; o handoff anterior, completo, na seção 12 dele.

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-07 (compactação pelo planejador sobre `497b0d0`/`e3ddeed`, sem mudar pareceres).

## 1. Estado

- **Diff da L4 onda 1** (`16e9b16`, `906fdcd`, `fe42285`, `2a3d17b`, `5a457cc`, sobre `3166661`): produção aceita por
  leitura; **entrega pendente de R1/R2** (`l4-policy-design.md` 5.16, evidência no histórico 11). R1: o teste D1 usa
  `CHECK` antes de indexar um vetor que o mutante deixa vazio. R2: o executor aceita SIGSEGV como derrubada. O
  `logic_error` de metadados é aceito. Sugestão ao codador: modelo barato, esforço baixo; médio se a classificação
  portátil pedir investigação.
- **Desenho da L4** aprovado com ajustes (`fb3182f`, contrato em 5.14).
- **CI Linux:** `ce2bac0` aprovado no diff (histórico 10); falta ler a execução real (`12c3db1` acrescentou o xvfb).
- **Pareceres vigentes de itens fechados:** T4.3 `t4-coherence-fix-plan.md` 11.7 (desenho 11.5.11); T4.2 10.7 e 10.9
  (desenho 10.5.13); renome no histórico 1 (aceite: instalação nova e modo portátil; C1 não bloqueia).
- **Documentos do revisor em vigor:** `implementation-plan-audit.md` (A1–A7 e a tabela de critérios),
  `ocarina-lichii-adaptation-study.md`, `model-selection.md`.

## 2. Leitura para continuar

`AGENTS.md`; este handoff; `l4-policy-design.md` 5.14 e 5.16; `model-selection.md` para a sugestão de modelo/esforço.
Para kernel, Ocarina ou otimização nova: `implementation-plan-audit.md` e `architecture-plan.md` 2.3.

## 3. Próximo passo

Revisar o delta de R1/R2 quando o codador entregar: guarda fatal no teste, classificação que recusa fatal, sinal,
exceção inesperada, seleção vazia e falha de ferramenta; harness e as 35 mutações repetidos. Não liberar o marco da
L4 nem o `main` sem a validação Windows (alvo `tests`, perfis de 5.10, A/B FE), que corre em paralelo.

## 4. Decisões que valem para as próximas revisões

- R1/R2 da L4 são bloqueios de validação, não de desenho nem de produção.
- `Composite`/scheduler: ownership aberto; H2a na mesma submissão continua hipótese. Qualquer mudança no dono do
  scheduler passa por esse item antes.
- Exigir receitas de emissão usadas na produção, oráculos independentes e autotestes das dependências; a gravação
  Vulkan real continua com limite de leitura e build declarado.
- Uma rodada por braço é triagem; aceite pede repetição alternada quando o resultado decide algo.
