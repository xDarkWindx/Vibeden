# Handoff: revisor
Atualizado: 2026-11-10 · `dev` no commit do parecer 7.5.48, sobre `6c38329` · `main` em `8c35f3f` (marco do T1)

## 1. Agora
- Em curso: 7.5, desenho do passo 3 aprovado, B12 fechado no desenho (7.5.48) · com planejador · volta: diff após fechamento e implementação.
- Próximo passo: fechar o desenho do passo 3 e emitir o pedido ao codador · quem: planejador · pronto quando: fechamento e pedido commitados.
- Depois, em ordem: delta de S13c-B1 a B4, pedido em S13.33; revisão do diff do passo 3 após fechamento; rodada Windows em `handoff-planner.md` 3.
- Bloqueio: nenhum no desenho do passo 3; S13c-B1 a B4 continuam em correção; 7.5-B11 é independente (7.5.40).
## 2. Leia antes de agir
- `native-shader-gaps.md` S13.31 e S13.28: parecer do diff e fechamento; próximos ids S13c-B5/D11, S13-B2/D2 e S13b-B2/D7.
- `perf-ledger.md` 0 e 2: como conferir uma afirmação de custo ou ganho e o saldo contra a âncora; custo acima do orçamento é [B] (`AGENTS.md` 2).
- `gpu-contract-inventory.md` 7.9.33: parecer do alcance escrito, B5 fechado, B6 preexistente; próximos ids 7.9-B7 e 7.9-D18.
- `gpu-contract-inventory.md` 7.5.48 e 7.5.47: delta aprovado do passo 3; B7 a B10 permanecem fechados em 7.5.43; próximos ids 7.5-B13/D22.
## 3. Aguardando validação
nenhum (lote Windows em `handoff-planner.md` 3).
## 4. Passagens em aberto
- Para planejador: passo 3 de 7.5-D2 · `6c38329`, parecer 7.5.48 · espera: fechamento; B12 fechado no desenho, D18 a D21 incorporadas; passos 1/2 aprovados; B11 à parte.
- Para planejador/codador: S13c-B1 a B4; planejador decide S13c-D6 a D10 · `42b3a6b`, parecer S13.31 · espera: correção e só o delta; D1 a D5 decididas em S13.28.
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
- Não repetir `4727400..559a45b`, `70fb303..12089f7` nem `85b827e..d789fb1`. Não repetir `1381605..9264b4a`; `uniform-wrapper` não prova índice uniforme. S13c-B3 é preexistente exposto pelo diff, não independente.
