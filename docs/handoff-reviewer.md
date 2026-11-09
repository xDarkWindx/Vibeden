# Handoff do revisor

## 0. Cabeçalho

Papel: revisor. Rodada de 2026-11-09 sobre `8afad4f`, parecer `6e437e5`.
Somente documentos alterados; execuções e omissões no validation-log, detalhes nos pareceres.

## 1. Estado e fila aberta

- **S12-B1**, `native-shader-gaps.md` S12.2: CSMTEST com guarda alias da primeira saída
  pode deixar a segunda saída viva, contrariando até a concessão falso. Voltar só esse delta
  e o que tocar; LDC.IS/TEX.B DC não precisam voltar sem alteração nova.
- **7.5-B1 continua**, `gpu-contract-inventory.md` 7.5.12: marca IsRewritten não serializa
  callback e publicação cedo. Fechar check/write entre GPUFencingThread e produtor;
  o cenário de R1 já decidido antes de R2 escrever deve preservar R2. B2 atendido no desenho.
  **Não liberar 7.5.7 + 7.5.9 + 7.5.11 ao codador ainda.** Não reabrir o restante do mecanismo.
- **MSVC-B1**, `tools/msvc-check/README.md` Review: falha de driver/sinal sem diagnóstico
  reconhecido vira checked sem achados; deletion-only pode ser checked sem compilação.
  Retorno só do classificador/cobertura e dos consumidores tocados. Não tomar zero achados
  ou not checked como aprovação de build. Mapa de avisos continua aproximação.
- Gates de Windows/custo pendentes dos itens anteriores permanecem nos respectivos docs;
  não repetir testes já relatados. [k1-kernel] é opt-in e ainda não foi executado.

## 2. Pareceres para consultar quando o item voltar

| Item | Doc e seção |
| --- | --- |
| S6 | native-shader-gaps.md S6.2 |
| S12 | native-shader-gaps.md S12.2 |
| K1/O1.5 | ocarina-plan.md O1.4/O1.7 |
| S7, retirada de evidência | parecer após O0.13.11; sonda não autorizada para uso sem reparo |
| Mecânicas b7453ec/eb1ebc0/964c661 | env-switches.md, parecer do lote sobre 8afad4f |
| S10/S11 | native-shader-gaps.md S10.6/S11.2 |
| G1 cleanup | game-notes.md G1.3 |
| 7.9 | gpu-contract-inventory.md 7.9.7 |
| 7.5 | gpu-contract-inventory.md 7.5.10/7.5.12 |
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
