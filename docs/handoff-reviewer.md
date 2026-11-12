# Handoff: revisor
Atualizado: 2026-11-12 (noite) · `dev` no commit do exame de rotina da semana, sobre `8e5cd7c` (pareceres S15.52 a S15.54, 7.9.36 e 7.10.35) · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: nenhum; as cinco peças de `inbox/reviewer.md` têm parecer (a do índice de logs já tinha: Logs.1).
- Próximo passo: corrigir S15-B6 e S15-B7 · quem: codador, pelo planejador · pronto quando: as condições "fecha quando" de S15.52 e S15.54.
- Depois, em ordem: deltas de 7.9-B7/B8 (CQ2) e 7.10-B8/B9 (CQ1) no desenho; Logs-B1/B2; Windows em `handoff-planner.md` 3.
- Bloqueio: S15-B6 (B4, limites combinados), S15-B7 (teste dos computes fora de fase), 7.9-B7/B8, 7.10-B8/B9, Logs-B1/B2.
## 2. Leia antes de agir
- `native-shader-gaps.md` S15.52 a S15.54: diff do B4, lote mecânico, computes; próximos ids S15-B8/D34.
- `gpu-contract-inventory.md` 7.9.36 e 7.10.35: desenhos CQ2 e CQ1; próximos ids 7.9-B9/D21 e 7.10-B10/D12.
- `ocarina-walk-design.md` 36: delta D5 aprovado; próximos ids Walk-B9/D12; Walk-D9/D10 mantidos.
- `perf-ledger.md` 0 e 2: método/saldo; custo acima do orçamento é [B] (AGENTS 2).
- `logs/README.md` Logs.1: verificador bloqueado; próximos ids Logs-B3/D2. `history/review-week-2026-11-12.md`: exame de rotina (Rot-D1 a D8; próximo Rot-D9). `history/code-smells-2026-11-12.md`: maus cheiros (Smell-D1 a D21; próximo Smell-D22), com o planejador.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: S15-B6 e S15-D23 a D30 (S15.52); S15-D23 pede decisão antes da rodada única (recusas onde a referência descarta a saída).
- Para planejador: S15-B7 e S15-D32/D33 (S15.54): S15-I1 e S15-I4 retirados, lista de S15-I3 trocada; o pedido 1 de `inbox/coder.md` perdeu o objeto.
- Para planejador: 7.9-B7/B8 e D18 a D20 (7.9.36); 7.10-B8/B9 e D7 a D11 (7.10.35); S15-D31 (S15.53); Logs-B1/B2/D1 (Logs.1) sem correção desde `a0d625d` (o item 1 da caixa repete o pedido já atendido).
- Para planejador/usuário: P-1/D1/D3, 7.11 (`58d4021`), 7.5-D2 passo 3 (`814d815`), S13c (`bb16eaa`), 7.9 alcance escrito (`559a45b`), 7.5 (`12089f7`) aprovados · espera: validações de `handoff-planner.md` 3.
- Para planejador: 7.9-B6, crítico preexistente independente (`8dc7044`, 7.9.33) · espera: ordenação por AGENTS 1; M5-D1 e Perf-D1/D2 (M5.2/Perf.1), M6-D1, O5-D7, 7.9-D5/D7, S15-D13, Walk-D9/D10/D11, S15-D9/D10 · espera: decisões e medidas nas fontes.
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Dump `_cs.ash` de título nativo começa em `0x50`; carregado em 0, o tradutor come uma instrução em cada quatro | `DumpImpl` ou `ComputeEnvironment` mudarem o `initial_offset` | `native-shader-gaps.md` S15.54 |
| Porte do B4 é fiel ao caminho nativo do Fritchii `4f5c531`; diferenças são as declaradas em S15.49 | diff novo em `emit_spirv_mesh.cpp` ou `DefineMesh` fora dessas | `native-shader-gaps.md` S15.52 |
| Alcance escrito aprovado; adaptador real cobre B5, resíduos aceitos por leitura | store dentro do ligado além da marca, ou divergência de alinhamento/fiação | `gpu-contract-inventory.md` 7.9.33 |
| Janelas: exceção de 4.1; B4 fechado com método real extraído | delta que altere a ligação fora do método testado | `gpu-contract-inventory.md` 7.9.22 e 7.9.29 |
| 7.5-B7 fechado pelo invariante "cauda com report implica lugar livre" | caminho novo de selo/registro fora de `Ledger::Seal`/`PrepareReport`; recusa de `Presync` num jogo | `gpu-contract-inventory.md` 7.5.43 |
## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); S10-D/S11-D com planejador; áreas não auditadas (`history/audit-2026-11-10.md` 2/5); não inferir dono do Composite por submissão (`gpu-contract-inventory.md` 7.8).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1, só para o braço base | `written` caiu lá; escrita a 8 MiB volta a ser candidata (7.9.14/15) |
| Ausência de ciclo e diff sugerido em 7.5.18/19 | cauda selada viajava em stub; delta tira o selo (7.5.22/25) |
## 8. Armadilhas desta tarefa
- 7.10: B3 decidido pelo usuário (apagar com alarme); não reabrir. 7.11: barreira de `CopyBufferToImage` coberta por `Flush`/upload-end (D6).
- Não repetir `4727400..559a45b`, `70fb303..12089f7`, `85b827e..d789fb1`, `1381605..9264b4a` nem os harnesses de S15.49; o clone do Fritchii da sessão some com o contêiner (`git clone --branch fritchii-v5.8.4 --filter=blob:none --sparse`).
