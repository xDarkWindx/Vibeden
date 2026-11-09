# Handoff do revisor

## 0. Cabeçalho

Papel: revisor. Rodada de 2026-11-09 sobre `aa33c67`, desenho C1 de `01cef3f`; parecer em game-notes.md C1.1.
Somente documentos alterados; execuções e omissões no validation-log, detalhes nos pareceres.

## 1. Fila e validações pendentes

- **C1: desenho aprovado, sem [B]**, por leitura. Planejador fecha C1 tratando D1–D3 de C1.1
  (assinaturas W/X, extensão/testemunhas e regressão do helper comum); só depois vai ao codador.
  Nenhuma implementação ou execução C1 nesta rodada. Retorno só nos gatilhos de AGENTS 2.

- Gates de Windows/custo pendentes dos itens anteriores permanecem nos respectivos docs;
  não repetir testes já relatados. [k1-kernel] é opt-in e ainda não foi executado.

## 2. Pareceres para consultar quando o item voltar

| Item | Doc e seção |
| --- | --- |
| C1 | game-notes.md C1/C1.1; fechamento do planejador ainda pendente |
| S6 | native-shader-gaps.md S6.2 |
| S12 | native-shader-gaps.md S12.5 |
| MSVC-B1 | tools/msvc-check/README.md, Delta review on 602d86f |
| K1/O1.5 | ocarina-plan.md O1.4/O1.7 |
| S7, retirada de evidência | parecer após O0.13.11; sonda não autorizada para uso sem reparo |
| Mecânicas b7453ec/eb1ebc0/964c661 | env-switches.md, parecer do lote sobre 8afad4f |
| S10/S11 | native-shader-gaps.md S10.6/S11.2 |
| G1 cleanup | game-notes.md G1.3 |
| 7.9 | gpu-contract-inventory.md 7.9.7 |
| 7.5 | gpu-contract-inventory.md 7.5.14 (desenho liberado: 7.5.7/7.5.9/7.5.11/7.5.13) |
| A3/A4 | gpu-produced-data-plan.md 13.20 |
| L4 | l4-policy-design.md 5.16–5.20 |
| T4 | t4-coherence-fix-plan.md 10.7/10.9/11.7 |

Pareceres anteriores completos e handoff arquivado: history/reviewer-2026-11.md.
Não reabrir itens encerrados por associação a um lote novo.

## 3. Deixas e regras vigentes

- Gather: largura de offsets e anchor gather-half-order-swapped continuam deixas do planejador.
- S11: medidas integrais c2f00/dda00, custo, cache e driver permanecem nos gates S11.2;
  Workgroup na interface SPIR-V 1.3 é achado preexistente para pedido próprio.
- AGENTS 2: todos os [B] da peça juntos; retorno só [B] e o delta tocado. Crítico fora do
  diff tem tratamento pela consequência; não commitar código de investigação.
- AGENTS 10: contagens num lugar só, handoff não é diário; itens encerrados saem da fila.
- Composite/scheduler: dono continua aberto, não inferir sincronização de uma submissão.
