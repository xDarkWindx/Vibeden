# Handoff: revisor
Atualizado: 2026-11-13 · `dev` no commit do parecer S15.62, sobre `f4829d3` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: nenhum; a caixa está atendida (S15.60, 7.10.36, 7.9.38, Perf 9.3, S16.5) e a entrega S15.61 tem parecer (S15.62).
- Próximo passo: decidir S15-D36 (aplicar o patch do item 3 antes do P1a) e S15-D37 · quem: planejador · pronto quando: decisão escrita e a rodada do Windows pedida.
- Depois, em ordem: delta Perf-B2 (CQ3, teste); Logs-B1/B2; diff dos desenhos aprovados.
- Bloqueio: Perf-B2 só no CQ3; Logs-B1/B2 anteriores. S15 sem [B] aberto.

## 2. Leia antes de agir
- `native-shader-gaps.md` S15.62: S15.61 aprovado, S15-B8 fechado, item 3 forma A, D36 a D40; próximos S15-B9/D41. S16.5: plano aprovado, D1 a D3; próximos S16-B1/D4.
- `gpu-contract-inventory.md` 7.10.36: CQ1 aprovado no delta; próximos 7.10-B10/D12. 7.9.38/7.9.39: CQ2 aprovado no delta e mantido na segunda leitura, B7/B8 fechados, D21 a D25; próximos 7.9-B9/D26.
- `perf-ledger.md` 9.3: CQ4/CQ5 aprovados; CQ3 bloqueado por Perf-B2; D4 a D6; próximos Perf-B3/D7. Método/saldo: 0 e 2.
- `logs/README.md` Logs.1: Logs-B1/B2 sem correção, próximos Logs-B3/D2. `history/review-week-2026-11-12.md` e `history/code-smells-2026-11-12.md`: decisões com o planejador.
- `ocarina-walk-design.md` 36: D5 aprovado, próximos Walk-B9/D12; deixas e pendências nas fontes.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador/codador: Perf-B2, só delta; S15-D34 a D40, Perf-D4 a D6, S16-D1 a D3 e 7.9-D21 a D23 para decisão no fechamento.
- Para planejador: CQ1/CQ2 aprovados (7.10.36/7.9.38), CQ4/CQ5 aprovados (Perf 9.3), S16 aprovado (S16.5); contexto/piloto ainda terão revisão no diff.
- Para planejador: Logs-B1/B2/D1 continuam como estavam; não repetir pedidos sem delta.

## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Dump nativo `_cs.ash` sem `.env` começa em `0x50`; valores de cbuf ausentes não provam execução real | mudança de `DumpImpl`/ambiente ou metadados completos | S15.54/S15.60 de `native-shader-gaps.md` |
| B4/computes aprovados no delta; parser é peça independente | diff novo nos caminhos aprovados | S15.60 de `native-shader-gaps.md` |
| CQ1: mapa do processo sem liberar; copiar antes de conferir | delta de dono, lifetime ou ordem | 7.10.36 de `gpu-contract-inventory.md` |

## 6. Aberto
`backlog.md` (inclui 7.9-B6, crítico deduzido independente); Windows em `windows-pending.md`.
## 7. Retirado
S15-I1/I4: artefatos da fase errada; motivo e limites em `native-shader-gaps.md` S15.54.
## 8. Armadilhas desta tarefa
- Há duas seções 7.10.35: parecer anterior e delta do planejador; 7.10.36 distingue. Não reabrir 7.10-B3 (decisão do usuário).
- Não repetir suítes/118 módulos de S15.55/S15.56 sem suspeita nova; os 118 verdes não validam imagem nem cbufs sem metadados.
