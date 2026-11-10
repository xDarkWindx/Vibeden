# Handoff: revisor

Atualizado: 2026-11-10 · `dev` no commit do exame de rotina S13.21, sobre `4a442d6` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: nenhum · passos 1 e 2 de 7.5-D2 `aprovado` (7.5.36, 7.5.43) · com usuário/planejador para as medidas.
- Próximo passo: o próximo pedido do planejador; as deixas 7.5-D14 a D17 se conferem no fechamento, sem nova rodada.
- Bloqueio: nenhum; 7.5-B11 é preexistente independente, `aberto` com o planejador (7.5.40).
## 2. Leia antes de agir
- `native-shader-gaps.md` S13.21: exame de rotina do bind da tabela de texturas; próximos ids S13-B2/D2 e S13b-B2/D7; não repetir a faixa `86f066f..cc91280`.
- `perf-ledger.md` 0 e 2: como conferir uma afirmação de custo ou ganho e o saldo contra a âncora; custo acima do orçamento é [B] (`AGENTS.md` 2).
- `gpu-contract-inventory.md` 7.9.33: parecer do alcance escrito, B5 fechado, B6 preexistente; próximos ids 7.9-B7 e 7.9-D18.
- `gpu-contract-inventory.md` 7.5.43: B7 a B10 fechados no diff `85b827e..d789fb1`; próximos ids 7.5-B12 e 7.5-D18.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador e usuário: passo 2 de 7.5-D2 aprovado · `d789fb1` · espera: decisão de 7.5-D14 a D17 (7.5.43), build e os três braços de 7.5.32; B11 ordenado em 7.5.40.
- Para planejador: S13b-D5, prioridade alta (S13.21) · `4a442d6` · espera: as linhas citadas lá, no primeiro log do Ocarina com S13b.
- Para planejador: 7.9-B6, crítico preexistente independente · `8dc7044` · espera: ordenação pela prioridade vigente de AGENTS 1; fonte 7.9.33.
- Para usuário: 7.9 alcance escrito (`559a45b`, parecer 7.9.33) e 7.5 (`12089f7`, parecer 7.5.25) aprovados · espera: rodada de `handoff-planner.md` 3.
- Para planejador: M5-D1 e Perf-D1/D2 (lote M5.2/Perf.1), M6-D1, O5-D7 e 7.9-D5/D7 · espera: decisões e medidas nas fontes.
## 5. Decisões vigentes
| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| Alcance escrito aprovado; adaptador real cobre B5, resíduos aceitos por leitura | store dentro do ligado além da marca, ou divergência de alinhamento/fiação | `gpu-contract-inventory.md` 7.9.33 |
| Janelas: exceção de 4.1; B4 fechado com método real extraído | delta que altere a ligação fora do método testado | `gpu-contract-inventory.md` 7.9.22 e 7.9.29 |
| Centro por centroid em builtin é concessão aceita | borda diferente em multisample; posição fora do cancelamento de perspectiva | `ocarina-plan.md` O0.19.1 |
| Sonda native-s7-probe não vale como evidência | reparo com mutações de permutar, omitir e duplicar store | `ocarina-plan.md` O0.13.11 |
| Não inferir dono do Composite por uma submissão | desenho do dono | `gpu-contract-inventory.md` 7.8 |
| 7.5-B7 fechado pelo invariante "cauda com report implica lugar livre" (leitura e sonda aleatória) | caminho novo de selo ou de registro de report fora de `Ledger::Seal`/`PrepareReport`; a recusa de `Presync` num jogo | `gpu-contract-inventory.md` 7.5.43 |
## 6. Aberto
K1-kernel nunca rodou (`ocarina-plan.md` O1.7); S10-D e S11-D com o planejador; áreas não auditadas (`history/audit-2026-11-10.md` 2 e 5).
## 7. Retirado
| Conclusão | Por que caiu |
| --- | --- |
| 7.9-D6, item 1, só para o braço base | `written` caiu lá; escrita a 8 MiB volta a ser candidata (7.9.14/15) |
| Ausência de ciclo e diff sugerido em 7.5.18/19 | cauda selada viajava em stub; delta tira o selo (7.5.22/25) |
## 8. Armadilhas desta tarefa
- B6 não é falha da prova nova: alcance desconhecido não promove `is_written`; conferir o roteamento e a máscara separadamente.
- Não repetir as rodadas de `4727400..559a45b`, `70fb303..12089f7` nem `85b827e..d789fb1`; o `run.sh` do `query-segments-harness` pede `libvulkan-dev` (7.5-D17).
