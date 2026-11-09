# Handoff do revisor

## 0. Cabeçalho

Papel: revisor. Rodada de 2026-11-09 sobre `acbbe0e`, delta V1-B1 `bfcb7f4`; parecer V1.4.
Fila vazia em `aa54ca0`. Docs reorganizados em 2026-11-09 (planejador): seções de um item juntas e quadro de estado
no topo; os números das seções não mudaram.
Somente documentos alterados; execuções e omissões no validation-log, detalhes nos pareceres.

## 1. Fila e validações pendentes

- **7.5: diff aprovado, sem [B]**, incluindo os três desvios com vereditos individuais em 7.5.18.
  Gates Windows/hardware/A-B ainda pendentes em 7.5.17/7.5.18; medir também preparação por draw sem
  oclusão e efeito global da espera forçada. Sem marco vencido. Nenhuma execução repetida nesta revisão.

- **C1: diff aprovado, sem [B]**; gates MSVC/Windows e jogos pendentes em game-notes.md C1.3/C1.4.
  Mutação de decoder com SIGSEGV não conta como kill normal; as mutações exigidas pelo fechamento
  têm testemunhas normais. Limites do build GCC e do checker sem cobertura em C1.4 D1/D2.

- V1-B1 encerrado: gates Windows/vídeo de V1.1/V1.3 permanecem, com parecer em V1.4.
- Gates de Windows/custo pendentes dos itens anteriores permanecem nos respectivos docs;
  não repetir testes já relatados. [k1-kernel] é opt-in e ainda não foi executado.

## 2. Pareceres para consultar quando o item voltar

| Item | Doc e seção |
| --- | --- |
| V1 | game-notes.md V1.4 (V1-B1 encerrado), V1.3 (relato/gates) |
| C1 | game-notes.md C1.4 (diff aprovado), C1.2 (fechamento), C1.3 (relato/gates) |
| S6 | native-shader-gaps.md S6.2 |
| S12 | native-shader-gaps.md S12.5 |
| MSVC-B1 | tools/msvc-check/README.md, Delta review on 602d86f |
| K1/O1.5 | ocarina-plan.md O1.4/O1.7 |
| S7, retirada de evidência | ocarina-plan.md, parecer logo depois de O0.13.11; sonda `tools/native-s7-probe` não autorizada para uso sem reparo |
| Mecânicas b7453ec/eb1ebc0/964c661 | history/reviewer-2026-11.md, última seção (parecer do lote sobre 8afad4f, movido de env-switches.md) |
| S10/S11 | native-shader-gaps.md S10.6/S11.2 |
| G1 cleanup | game-notes.md G1.3 |
| 7.9 | gpu-contract-inventory.md 7.9.7 |
| 7.5 | gpu-contract-inventory.md 7.5.18 (diff aprovado), 7.5.15 (fechamento), 7.5.17 (gates Windows/custo) |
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
  O parecer entra junto das seções do item e atualiza a linha do item no quadro do topo do doc.
- Sem revisão: correção de build `2a836bf` (V1.3), para o próximo lote mecânico; a reorganização dos docs.
- Composite/scheduler: dono continua aberto, não inferir sincronização de uma submissão.
