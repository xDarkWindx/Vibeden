# Estudo do caminho crítico do Ocarina

O que vale é a seção 9, o estudo 3 (2026-11-25): uma análise de cima para baixo do quadro na base nova, contra as
referências, antes de escolher o próximo corte. Os estudos 1 (seções 1 a 7) e 2 (seção 8, passo travado e plano SL) estão no
registro `history/critical-path-study-record.md`.

| Item | Estado | Onde |
| --- | --- | --- |
| CP-0 a CP-5 | estudo 1: `encerrado`; os Blocos Críticos 1 a 4 saíram dele e foram medidos (`draw-path-plan.md` 32.115) | registro, 1 a 7 |
| CP-7 | estudo 2: passo travado entre Frente e Trás e o plano SL; resolvido em outra forma pela base nova (`draw-path-plan.md` 32.190 a 32.201) | registro, 8 |
| CP-8 | estudo 3: o quadro da base nova de cima para baixo, contra Fritchii e Lichii na mesma cena; `aguarda pedido` (capturas do testador) | seção 9 |

## 9. Estudo 3 (2026-11-25): o quadro da base nova de cima para baixo, antes do próximo corte (CP-8)

**Por quê.** De 32.204 a 32.212 os cortes de 0,5 a 1 ms escolhidos por perfil de uma thread empataram (`render_catch_ups`,
`grouped_storage`, `uniform_page_memo`, `keep`); os que renderam (`nrte` −7,4 ms, `inline_upload_runs` −2,2) mudaram a
forma do trabalho, não um ponto dele. Este estudo escolhe pela forma: como o quadro se reparte entre as threads, quem
espera quem, e o que as referências fazem diferente na mesma cena. **Regra: nenhum pedido de corte sai antes dele.**

### 9.1 O que medir (testador, uma sessão, Ocarina embaixo da sacada)
1. **Nós, `base-nova`:** captura de CPU com pilhas **e trocas de contexto** (Concurrency Visualizer ou ETL do kernel com
   `CSwitch` e `ReadyThread`), ~4 s na cena, convertida no PC com `tools/diagsession-json` e o PDB do build; o `.etl` do
   kernel passa também por `tools/etl-ledger` (quem dorme, quanto e quem acorda).
2. **Fritchii v6.2 e Lichii**, a mesma captura no mesmo ponto do mesmo save, se o save abrir neles embaixo da sacada
   (o PDB do Fritchii v6.2 é público; o do Lichii, se não houver, a captura vale sem nomes para o ledger).
3. Uma `medio` de `base-nova` na mesma sessão, para as linhas de estatística do mesmo momento.

### 9.2 O que sai dele (planejador)
- O quadro de cada um como cadeia: por thread, trabalho, giro, sono e quem acordou; o caminho crítico de um quadro típico.
- Por thread, o trabalho dividido em blocos funcionais (decodificar listas, macros, registradores, draw, compute, upload,
  leitura de volta, entrega à render, gravação Vulkan, submit), lado a lado com as referências.
- **Uma lista curta de diferenças de forma** (o que a referência faz em outra thread, de outro jeito ou não faz), cada uma
  com o tamanho medido; o próximo pedido sai do topo dela, com o critério escrito antes de medir.

