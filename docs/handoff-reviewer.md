# Handoff do revisor

Estado atual e ponteiros. O registro de cada revisão (evidências, sondagens, contagens) está em
`docs/history/reviewer-2026-11.md`; o handoff completo até `dfd0c53` está na seção 22 dele.

## 0. Cabeçalho

- Papel: revisor. Escrito em 2026-11-09 sobre `dfd0c53`, no enxugamento dos handoffs feito pelo planejador (`AGENTS.md` 10);
  nenhum parecer mudou. Última rodada: parecer `59de435` sobre `4b927a0`.

## 1. Estado

- **Última rodada encerrada sem [B]:** S10-B1/B2/B3 (`native-shader-gaps.md` S10.6), S11 contra `hmma-design.md` (S11.2),
  G1.1 (`game-notes.md` G1.3).
- **Fila, sem parecer** (a ordem e o motivo estão em `handoff-planner.md` 4):
  1. S6 `bffb524` (S6.1);
  2. `b7453ec`, mecânica do planejador;
  3. delta 7.5.11, antes de o 7.5.7 + 7.5.9 ir ao codador;
  4. S7-B1: resposta do planejador em `ocarina-plan.md` O0.13.11.
- **[D] que continuam valendo:** gather passa offsets de 8 bits ao extrator comum de 6 (domínio sem prova); 79 de 85 aceitos
  não prova valor; medida integral de `c2f00`/`dda00` e custo do S11 pendentes; `Workgroup` na interface SPIR-V 1.3 e o anchor
  `gather-half-order-swapped` aguardam decisão do planejador.

## 2. Pareceres vigentes por item

Ler só quando o item voltar como delta ou como base de outro; não reabrir por hábito.

| Item | Parecer |
| --- | --- |
| S10, S11 | `native-shader-gaps.md` S10.1.1, S10.4, S10.6, S11.2 |
| S1 | S1.5 |
| S3, S4, S5, O1c, S9, O1g, S7 | `history/review-queue-2026-11-08.md` (S9 e O1g: 6 e 7; S7-B1: 7) |
| 7.9 | `gpu-contract-inventory.md` 7.9.1, 7.9.4, 7.9.7 |
| 7.5 | 7.5.10 |
| 7.8, 7.7 | 7.8.4; 7.7.7 |
| K1 | `ocarina-plan.md` O1.4 |
| A3/A4 | `gpu-produced-data-plan.md` 13.20 (deixas de 13.18) |
| L4 | `l4-policy-design.md` 5.16 a 5.20 |
| T4.3, T4.2 | `t4-coherence-fix-plan.md` 11.7 (desenho 11.5.11); 10.7 e 10.9 (desenho 10.5.13) |
| T1/G3 | `e574c9e` |
| Renome, CI Linux | `history/reviewer-2026-11.md` 1 e 10 |

Documentos do revisor em vigor: `implementation-plan-audit.md` (A1–A7 e a tabela de critérios),
`ocarina-lichii-adaptation-study.md`.

## 3. Decisões que valem para as próximas revisões

- `AGENTS.md` 2, revisto em 2026-11-09: todo desenho e todo código passam por uma revisão; não repetir teste já rodado e
  relatado; testar a fundo e investigar fora do diff quando algo não cheirar bem; ambiente local livre, sem commitar código.
- `Composite`/scheduler: dono em aberto; H2a na mesma submissão continua hipótese. Qualquer mudança no dono do scheduler passa
  por esse item antes.
- Exigir receitas de emissão usadas na produção, oráculos independentes e autotestes das dependências; a gravação Vulkan real
  continua com limite de leitura e build declarado.
- Uma rodada por braço é triagem; aceite pede repetição alternada quando o resultado decide algo.
- O legado é referência diferencial, não prova de correção; capturas que mudam sincronização têm classe de contrato.
- `OnCPUWrite` também muda rastreio; bitmap não retira sozinho seu lock. Os 80% antigos de macro no ring incluem draws; não
  estimar ganho de HLE por esse total (`architecture-plan.md` 5.2.2).
