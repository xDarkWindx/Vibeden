# Desempenho: âncoras, saldo do orçamento e confiabilidade das medidas

Lugar único do **saldo de desempenho** por jogo de referência e do que se sabe sobre as métricas. Regra em `AGENTS.md` 4
(orçamento cumulativo) e 7 (método). Números tirados com `tools/perf-report/perf_report.py` dos logs de `docs/logs/`.

| # | Item | Estado | Onde |
| --- | --- | --- | --- |
| Mapa | **a ordem do trabalho de desempenho, num lugar só** (A a H) | vivo | "Mapa de desempenho", logo abaixo |
| L1 | âncora e saldo do FE (praça) | vivo; saldo −3,5% em FPS em 2026-11-14 (`dev` `547225b`, uma partida por braço) | seção 2 |
| L2 | âncora do Ocarina (cena 3D andando) | `aberto`; sem rota reproduzível, só razões por draw | seção 2 |
| L3 | âncoras do Bananza e do Pokopia | `aberto`; nenhuma medida neste método | seção 2 |
| Perf-report | alinhamento e conferência do CSV | `encerrado`; Perf-B1 fechado no delta | seção 3, itens 7 a 9 |
| P1 | relatório por quadro dentro do emulador (o que a ferramenta calcula por fora) | `aberto`; mecânica | seção 4 |
| P2 | espera das threads do jogo, por thread | `aberto`; localizada | seção 4 |
| P8 | o que custa dentro de `FillImageViews` (span `resolve`) | `aprovado` por leitura no exame de rotina de 2026-11-12 (`history/review-week-2026-11-12.md` 3; Rot-D8); respondeu: é upload de imagem recriada (`gpu-contract-inventory.md` 7.10.1). O defeito do diagnóstico (o hash lia o buffer de staging mapeado no upload acelerado e derrubava o FE com as estatísticas ligadas) foi corrigido em `87ea070` | seção 4; `history/mechanical-lot-2026-11-10.md` P8 |
| P3 | `other busy` da thread de trás, repartido | `aberto`; localizada; **é o segundo maior custo do Ocarina** | seção 4; seção 2, "Parado na saída da cabana", itens 5 e 6: é volume do anel, e um terço são pares de draw vazios |
| P4 | modo só de quadros, sem os carimbos | `aberto`; localizada | seção 4 |
| P5 | contador `buffer downloads queued` dando a volta | `aberto`; localizada | seção 4; `gpu-contract-inventory.md` 7.9.30 |
| P6 | perfil de CPU e uso da GPU, uma captura por jogo (usuário) | `aberto`; sem código; GPU em ~70% segundo o usuário | seção 4; Ocarina: `181030` (andando) e `084755` (parado na saída da cabana, seção 2) |
| P7 | carga e engasgo de shader: pipelines criados, tempo de cada etapa, reaproveitamento do cache em disco | `aberto`; **primeiro item da rodada** (usuário, 2026-11-10) | seção 5 |
| R1 | **rodada de otimização** (P1 a P6 e o que eles apontarem; não confundir com CQ1 a CQ5 da seção 9) | `parado`; decisão do usuário de 2026-11-10: primeiro o Ocarina rodar razoavelmente | seção 5 |
| Lev-9 | código desde 10/11 e caminho quente: CQ1 a CQ5 | CQ1: desenho `aprovado`; CQ4/CQ5: diffs `aprovado` (9.5); CQ3: delta do desenho `aprovado`, Perf-B2 fechado (9.5), falta fechamento/implementação; CQ2: diff `aprovado` (7.9.53); ordem no mapa | seções 9 a 9.3; `gpu-contract-inventory.md` 7.9.38 e 7.10.36 |
| Lev-8 | API Vulkan (1.1/1.2 contra 1.3), estruturas de dados e número de chamadas no caminho quente | `encerrado`; nada a ganhar na API; candidatos E1 a E7 em P-5, escritas de macro em bloco em P-4, a opção B no Ocarina em `future-optimizations-plan.md` 10.8; corrige a leitura do laço do anel (8.3) | seção 8 |

## Mapa de desempenho: o lugar único da ordem (planejador, 2026-11-12; pedido do usuário)

**Regra deste mapa.** A **ordem** do trabalho de desempenho mora só aqui. O **estado** de cada item continua no quadro do doc
dele (`AGENTS.md` 10, um fato num lugar), e a linha daqui aponta para lá. Quem muda a ordem muda esta seção; quem muda um
estado muda o quadro do item e, se a ordem mudar, esta seção no mesmo commit. Os outros docs que falam de desempenho
(`ocarina-walk-design.md`, `ocarina-plan.md`, `future-optimizations-plan.md`, `back-thread-split-plan.md`,
`gpu-contract-inventory.md` 7, `native-shader-gaps.md` S15.44) apontam para cá quando o assunto é a ordem. Nada foi
movido nem renumerado para montar o mapa: o código cita seções de `perf-ledger.md` e de `ocarina-walk-design.md` pelo
número (`grep` de 2026-11-12).

### M.1 Onde o tempo vai hoje (consolidado; grau em cada linha)

- **Ocarina, parado na saída da cabana** (o ponto de medida reproduzível; partida `084755`, build `23e3908`; seção 2,
  "Parado na saída da cabana"; medido, uma partida): **28,3 FPS, quadro de 35,4 ms.** O limite é a **cadeia de comandos**
  entre a frente e a trás, não o jogo, porque a frente nunca espera o jogo mandar trabalho.
  - **Frente:** 21 ms esperando drenos da trás (`semaphore acquire` 11,5; `macro memory` 9,2); 5,6 ms em
    `ReleaseFences(true)`; 8,8 ms de trabalho próprio.
  - **Trás:** 27,3 ms ocupada: `prepare draw` 11,2 (1.980 draws de 5,65 µs), `other busy` 10,6 (127,6 mil escritas de
    macro), envio em linha 2,9, compute 2,0.
  - **Para a meta:** média de 30 FPS pede ~2 ms a menos; `1% low` de 25 pede ~1,6 ms a menos no p99.
- **Ocarina andando** (`gpu-contract-inventory.md` 7.10.32 e 7.10.33; medido, uma partida por braço): 31,9 FPS com
  `GPU Clocks` em `Normal` e 266 quedas abaixo de 25 FPS por minuto. O custo é criar e reenviar a sombra de resolução
  dinâmica e construir pipeline novo (as travadas).
- **FE na praça** (seção 2; medido): ~19,5 FPS contra um teto de 30 no console; a trás é o limite em 82% do quadro. As
  threads do jogo somam ~44 ms por quadro esperando os locks dos caches em `OnCPUWrite` (seção 3; quanto disso é "jogo" é
  hipótese). Saldo do `dev` contra a âncora `c95aa82`: −4,3% em FPS pela ferramenta corrigida (seção 3, item 6).
- **Bananza e Pokopia:** sem medida neste método (L3).
- **Interferência das ferramentas:** as estatísticas custam até ~0,5 FPS no FE saudável; gravar perfil de CPU, ~20% (seção 2).

### M.2 A fila, em ordem

A ordem segue o `AGENTS.md` 1: o que faz um jogo rodar e mostrar a imagem certa vem antes (hoje: B2b, B3, B4, B5 em
`native-shader-gaps.md` S15). No desempenho, primeiro as medidas que decidem o rumo, depois o que é barato e já medido, e
por último o que é contrato. **Ganho** é por quadro no ponto de medida da linha, com o grau.

| # | Item | Ganho esperado | Classe | Estado (no doc do item) | Depende de | Onde |
| --- | --- | --- | --- | --- | --- | --- |
| **A. Medidas que decidem (sem código, na rodada do usuário)** | | | | | | |
| A1 | **C-R**: o Fritchii na mesma vista, com `EDEN_NX2_GPU_PROFILE=1` | decide se C-1 a C-4 são o caminho (mesmo trabalho por quadro ou menos) | medida | **feito** (2026-11-12): mesmo trabalho por quadro na referência (~1.750 contra 1.624 draws), a 42 a 45 FPS; a diferença é custo, então C-1 a C-4 são o caminho | — | seção 2, "Noite de 2026-11-12" |
| A2 | **Perfil de CPU sem estatísticas** (perfil `play`, saída da cabana) | base de CQ1, CQ2, CQ4 e do giro do `Drain`, sem a interferência delas | medida | **feito** (2026-11-12, `171936`): a repartição da trás é a mesma com e sem estatísticas (diferenças de até ~1 ponto) | — | seção 2, "Noite de 2026-11-12" |
| A3 | **C-00** (`play` contra `base`) e **C-0** (`Force maximum clocks`) | o custo das estatísticas e do relógio forçado | medida | `aberto` (pedida ao usuário) | — | seção 2, "Parado na saída da cabana" |
| A4 | **D4 e D5** no Windows (destino de cada `draw.end`; o que a espera forçada de fence entrega) | decide C-2 e quanto de C-1 é seguro | medida (diagnóstico pronto) | **feito** (`0edacc7`, `180606`): ~11 mil pares por quadro só acumulam instância; os vazios são ~30; 28% das esperas forçadas são quietas, e as pendentes entregam ~41 MB/s | — | `ocarina-walk-design.md` 37 |
| **B. Baratos, localizados, já medidos (podem ir ao codador em paralelo ao shader)** | | | | | | |
| B1 | **CQ4**: `IsRegionGpuModified` com mapa de páginas na frente da árvore | ~0,7 ms da trás (estimativa: 2,48% de tempo próprio; 830 mil consultas/s, 98,6% negativas) | localizada | `aprovado` (9.5), falta Windows | — | seções 9.1 a 9.3 |
| B2 | **CQ2 + CQ2b**: o binding guarda a chave e o resultado (storage, uniform, vértice, índice) | ~1 ms da trás no storage (4,3%), mais parte dos 2,97% de `GpuToCpuAddress` | P1 contrato, P2–P4 localizadas | CQ2: diff `aprovado` (7.9.53), falta Windows; geração publicada depois da tabela, três memos; caches por thread decididos pela rodada | — | `gpu-contract-inventory.md` 7.9.37/38/53; seção 6, item 11 |
| B3 | **CQ1**: alarme de faixa descartada sem trava e sem conferir duas vezes | ~0,2 ms na frente e ~0,2 ms numa thread do jogo | contrato (threads) | `aprovado` (desenho, delta 7.10.36) | mesma estrutura de CQ4 | `gpu-contract-inventory.md` 7.10.34 a 7.10.36 |
| B4 | **CQ3**: tabela em buffer de 1 elemento decodificada direto, sem copiar nem comparar | o reaproveitamento por bytes nunca acerta na cabana (0%); ganho não medido | localizada | `em desenho`: delta de Perf-B2 aprovado em 9.5, com o planejador para fechamento | — | seções 9.1 a 9.3.1 |
| B6 | **CQ6**: `ConfigureImpl` calcula por draw fatos que só dependem do pipeline e testa 12 guardas de `static thread_local` por draw (Smell-D10) | não medido; roda em todo draw | localizada | `aberto` (estrutura e desempenho juntos, quando a área for tocada) | — | `history/code-smells-2026-11-12.md` 2 e 6 |
| B5 | **CQ5**: classe do método numa tabela de um byte, na frente | pequeno (o `switch` é 6,9% do `FrontWrite`) | mecânica | `aprovado` (9.5), falta Windows | — | seções 9.1 a 9.3 |
| **C. A cadeia do Ocarina parado (o maior ganho; contrato)** | | | | | | |
| C1 | **C-1**: não bloquear a frente em `ReleaseFences(true)` quando a espera não muda a resposta | até 5,6 ms (teto, hipótese) | contrato | `aberto` | A1, A4 (D5) | seção 2 (tabela C); `ocarina-walk-design.md` 30; fork: itens 4 e 5 da seção 6 |
| C2 | **C-3**: acquire satisfeito sem dreno; o que só outro canal satisfaz, suspenso sem dreno | dentro de ~2,5 ms de sobreposição perdida | contrato | `aberto` (junto com C-1) | A1 | idem |
| C3 | **C-2** (P-4 refeito): o par `draw.begin`/`draw.end` que não vira draw, barato | 1/3 a 2/5 do `other busy` (3,5 a 4,4 ms; hipótese) | contrato | `entregue` (`84c9e69c`, `ocarina-walk-design.md` 42), sem revisão do diff, falta Windows | A4 (D4) | `ocarina-walk-design.md` 5, 30 e 38; fork: itens 9 e 16 da seção 6 |
| C4 | **C-4 / P-5**: custo por draw (11,2 ms) | o que B1 a B4 não levarem; candidatos E1 a E7 | localizada a contrato | `aberto` | B1 a B4 medidos | `ocarina-walk-design.md` 6; seção 8.4; fork: item 10 |
| **D. Ocarina andando (as quedas)** | | | | | | |
| D1 | **P-2**: envio pulado da imagem nova que uma cópia escreve inteira; alvo substituído | 57% a 78% dos bytes enviados têm cópia que os cobre (medido, D1) | contrato | `aberto` (destravado; falta o desenho) | — | `ocarina-walk-design.md` 4; fork: itens 14, 15, 18 e as linhas 7.10 da seção 6 |
| D2 | **P-3**: travadas por pipeline recusado ou novo | o que sobrar depois do shader (S13d feito; B2b a B5) | — | `aberto` (depende do shader) | rodada da noite | `ocarina-walk-design.md` 3; `native-shader-gaps.md` S15; fork: itens 19 a 21 |
| **E. FE** | | | | | | |
| E1 | **Saldo contra a âncora** antes do `main` (uma partida de cada braço no mesmo dia) | é obrigação, não ganho | medida | `aberto` (pedida ao usuário) | — | seção 2; `handoff-planner.md` 3 |
| E2 | **Locks dos caches nas threads do jogo** (`OnCPUWrite`, ~44 ms por quadro somados) | não medido no quadro; hipótese de parte do tempo "do jogo" | contrato | `aberto` | P2 (seção 4) | seção 3; fork: itens 8 e 1 da seção 6 |
| **F. Custo de desenhar mais (entra com a imagem)** | | | | | | |
| F1 | **B4 mesh**: P1 a P6 de desempenho no desenho | o que o mesh custar vai ao saldo do Ocarina; P1 (poda das saídas) é o maior | contrato | `em desenho` (no revisor) | — | `native-shader-gaps.md` S15.44 |
| **G. Ferramentas de medida** | | | | | | |
| G1 | P7: carga e engasgo de shader (pipelines, etapas, cache em disco) | ferramenta | localizada | `aberto` | — | seção 5 |
| G2 | P1 (relatório por quadro), P2 (espera por thread), P4 (só quadros), P5 (contador que dá a volta) | ferramenta | localizada | `aberto` | — | seção 4 |
| **H. Estacionado (com o motivo)** | | | | | | |
| H1 | Opção B (engine e rasterizador separados) | — | estrutural | `parado`: a cadeia já é quase serial; espera C-1 e C-3 | C1, C2 | `future-optimizations-plan.md` 2 e 10.8 |
| H2 | Opções C0 e C (descriptor sets persistentes; heap bindless) | — | estrutural | `parado`: medir o custo por draw depois de B1 a B4 | C4 | `future-optimizations-plan.md` 3, 4, 10 |
| H3 | Decodificação AV1 nas congeladas da abertura | — | — | `aberto` (segue em `video-plan.md`) | — | `video-plan.md` (O1g, V-h) |
| H4 | Portes de fork ainda sem triagem (seção 6: 25 itens mais 6.1 e as linhas 7.10) | — | — | `parado` (os citados acima entram com o item; o resto espera triagem na rodada de otimização) | — | seção 6 |
| G3 | `translate_profile` do Fritchii (tempo de tradução por etapa): decide as travadas de P-3 | ferramenta | localizada | `aberto` (entra cedo no S16) | — | `native-shader-gaps.md` S16.3 |
| H6 | Soma atômica de float por compare-exchange (`f32_add_cas` no storage e, desde o item 1 do codador, no global) no lugar do atômico float nativo (`VK_EXT_shader_atomic_float`) | não medido; o laço repete sob disputa | localizada | `parado` (retoma quando um compute com essa soma aparecer no perfil) | — | `inbox/coder.md` (nota do item 1); `emit_spirv_atomic.cpp` |
| H5 | Trocar chamadas do Vulkan 1.1/1.2 por 1.3; assembly e constante mágica | nada a ganhar | — | `encerrado` | — | seção 8 |

### M.2.1 Ranking por ganho estimado (Ocarina parado na saída da cabana, quadro de 35,4 ms; planejador, 2026-11-12)

O ganho de cada linha é o teto ou a estimativa dita, **não somável**: a cadeia frente/trás é quase serial (seção 8.5), e
um ganho só aparece no quadro se tirar tempo da thread que limita naquele momento. A ordem de execução continua a de M.2
(medidas primeiro, depois o barato, depois o contrato). Este ranking só diz onde está o dinheiro.

| Pos. | Item | Ganho estimado por quadro | Grau | Thread | Esforço |
| --- | --- | --- | --- | --- | --- |
| 1 | C-1 (`ReleaseFences(true)` sem bloquear quando não muda a resposta) | até 5,6 ms | teto, hipótese | frente | contrato |
| 2 | C-2 (pares de draw vazios; o antigo P-4) | 3,5 a 4,4 ms | hipótese (1/3 a 2/5 do `other busy`) | trás | contrato |
| 3 | C-3 (acquire sem dreno) | até ~2,5 ms | teto, hipótese | frente e trás | contrato, junto com C-1 |
| 4 | CQ2 + CQ2b (binding guarda chave e resultado; item 11 do Fritchii) | ~1 ms ou mais | estimativa do perfil (4,3% da trás, mais parte de 2,97%) | trás | localizada |
| 5 | CQ4 (`IsRegionGpuModified` com mapa de páginas) | ~0,7 ms | estimativa do perfil (2,48% da trás; 98,6% negativas) | trás | localizada |
| 6 | CQ1 (alarme de faixa descartada) | ~0,2 ms na frente, mais ~0,2 ms numa thread do jogo | estimativa do perfil | frente e jogo | contrato |
| 7 | CQ3 (tabela de 1 elemento sem copiar nem comparar) | pequeno, não medido | o reaproveitamento nunca acerta (0%) | trás | localizada |
| 8 | CQ5 (classe do método numa tabela) | pequeno | estimativa do perfil (6,9% do `FrontWrite`) | frente | mecânica |
| — | C-4 (custo por draw, 11,2 ms) | o que sobrar depois de 4, 5 e 7 | — | trás | aberto |
| — | P-2 (Ocarina **andando**: envio pulado) | não comparável: outra cena; 57% a 78% dos bytes enviados têm cópia que os cobre | medido (D1) | trás | contrato |
| — | Giro do `Drain` antes de dormir | desconhecido | hipótese (a frente gira no núcleo da trás?) | frente | medida primeiro |

**Para a meta da cabana** (média de 30 FPS: ~2 ms; `1% low` de 25: ~1,6 ms no p99), os itens 4 e 5 juntos já chegam
perto na thread de trás, se ela for o limite naquele trecho. Os itens 1 a 3 têm o ganho maior, mas dependem de C-R e
D4/D5 (grupo A) e são contrato.

### M.3 Onde mora cada assunto de desempenho

| Assunto | Doc e seção |
| --- | --- |
| Âncoras, saldo, partidas de comparação | este doc, seção 2 |
| Como medir e o que cada métrica não vê | este doc, seções 0 e 3; `AGENTS.md` 7 |
| O que falta medir (P1 a P7) | este doc, seções 4 e 5 |
| Levantamentos: forks (6), `fefw-recomp` (7), API e estruturas (8), código desde 10/11 e caminho quente (9) | este doc |
| Desenhos e diagnósticos do Ocarina (P-1 a P-5, D1 a D5, decisão C) | `ocarina-walk-design.md` (quadro no topo) |
| Contratos de cache que um ganho toca (queries 7.5, storage 7.9 e CQ2, imagens 7.10 e CQ1, ASTC 7.11) | `gpu-contract-inventory.md` 7 |
| Custo de shader e do mesh | `native-shader-gaps.md` (S13c, S15.44) |
| Opções estruturais da thread de trás | `future-optimizations-plan.md` |
| História do split frente/trás | `back-thread-split-plan.md` (referência) |
| Estado do Ocarina fora do desempenho (boot, vídeo, queda do driver) | `ocarina-plan.md` |

## Meta de jogabilidade (usuário, 2026-11-11)

"O ideal é pelo menos 30 e nunca cair abaixo de 25, senão pra mim é injogável (exceto em jogos por turnos, que dá pra ser
mais tolerante)." Medida no trecho jogado, sem carga (`AGENTS.md` 7, métrica 0):

| Classe | Jogável | Ideal |
| --- | --- | --- |
| Ação (Ocarina, Bananza, Pokopia) | **quedas abaixo de 25 FPS (quadro acima de 40 ms) por minuto de jogo perto de zero** e `1% low` ≥ 25 FPS | média ≥ 30 FPS |
| Ocarina, em particular | a lógica anda um passo por quadro (usuário, 2026-11-11: no Fritchii também; no console o normal é a velocidade de 60 FPS): abaixo de 60 o jogo fica em câmera lenta. **Adendo do usuário (2026-11-11):** o Fritchii traz instalado e ligado por padrão um add-on "dynamic fps" que acerta a velocidade do Link com o FPS variando; nas comparações do usuário ele estava desligado. Aqui não existe | **60 FPS** para a velocidade certa sem o add-on |
| Por turnos (FE) | mais tolerante; o limite não foi dito (perguntar quando for decidir algo pelo FE) | média ≥ 30 FPS (o console mira 30, seção 7) |

**A média não decide (usuário):** "imagina tá a 50 FPS e cai a 10 a cada 5 segundos. A média vai ser alta, mas o jogo
vai ser injogável." Nesse exemplo a média fica perto de 49 FPS. Já o `0,1% low` dá 10 FPS (1 quadro em cada 250 é 0,4%
dos quadros) e a contagem dá **12 quedas por minuto**. Por isso a meta é lida em duas medidas juntas:
- **quedas por minuto**, contadas no CSV: quadros acima de 40 ms, e também acima de 50 e de 100 ms. Diz com que
  frequência o jogo trava e não depende de quantos quadros a partida teve;
- **`1% low`**, que diz quão fundo vão as quedas (`AGENTS.md` 7, métrica 0). O usuário trocou o `0,1% low` por ele em
  2026-11-11: nas partidas que dá para rodar, o `0,1% low` é um quadro só.
Uma travada que se repete conta sempre. Uma travada única (shader novo) aparece na contagem e é investigada como
defeito; não se esconde na média.
**Onde estamos (uma partida, 7.11.15, `c572460`, `Bc3`):** Ocarina parado, 47 FPS de média e **0 quedas por minuto**
abaixo de 25. Andando, 22 FPS de média: **976 quadros por minuto acima de 40 ms**, ou seja, quase todo quadro, e nenhum
acima de 100 ms. Ao andar o jogo não trava, ele é lento por inteiro: o que falta é a média ao andar. No braço
`Uncompressed`: 23 quedas por minuto parado e 16 por minuto acima de 100 ms andando.

## 0. Como usar as métricas (leia antes de afirmar qualquer custo ou ganho)

Vale para os três papéis. O porquê de cada regra está na auditoria da seção 3.

**Passo a passo, para toda rodada de medida:**

1. **Confira a configuração no log**, não no nome do arquivo: commit, chaves, linhas `[Policy]` e a linha do item.
2. **Rode a ferramenta** em cada partida: `python3 -I tools/perf-report/perf_report.py <log>[.gz]`. Cena abaixo de 40 mil
   draws/s (Ocarina, Pokopia): `--from S --to S` com a janela em segundos do log, e diga a janela no relato.
3. **Antes de comparar duas partidas, compare os draws por quadro.** Diferença acima de ~1% quer dizer cena diferente:
   não compare FPS. Compare só razões (tempo por draw, por pacote, por dispatch) e diga que é isso.
4. **Decida pelo tempo de quadro (ou FPS) do CSV.** É o número que vai para o saldo da seção 2.
5. **Localize pela repartição por quadro:** trás ocupada, espera pelo jogo, espera da frente, espera de lock. Só então
   desça ao tempo da trás por draw e aos spans, e só se a trás for o limite (ocupada acima de ~80% do quadro).
6. **Lance o resultado no saldo** (seção 2), contra a âncora e não contra o commit anterior, no commit da análise.

**Como escrever o resultado:**

- Sempre com: build, jogo, cena, perfil, quantas partidas por braço, e o que não rodou.
- "X% mais lento" é em tempo de quadro. Se o número for de outra métrica, diga qual ("+2,8% de tempo da trás por draw").
- Uma partida por braço é triagem: escreva "uma partida". Diferença menor que ~1,5% com duas partidas por braço não
  está demonstrada; escreva "não foi demonstrada diferença" (`AGENTS.md` 5.5), nunca "sem custo".
- Ganho e custo do mesmo item em jogos diferentes vão os dois; um não paga o outro.

**Erros que já aconteceram aqui (não repita):**

| Erro | O que aconteceu | Regra |
| --- | --- | --- |
| julgar pelo tempo da trás por draw | o FE perdeu 35% do FPS com essa métrica parada; e ela deu +2,8% onde o quadro piorou 4,1% | passos 4 e 5 |
| medir um caminho comum num jogo só | os segmentos de oclusão custavam ~5% no FE e custam 42% da thread no Ocarina | medir em cada jogo de referência que passa pelo caminho (`AGENTS.md` 4) |
| medir contra o pai de cada item | cada item passou e o lote somou −7,5% | saldo contra âncora (seção 2) |
| medir o Ocarina parado | 30 FPS parado, 7 andando: os draws por quadro quadruplicam | ponto de medida de `AGENTS.md` 7 |
| ler um relatório solto | um relatório de 4 s varia 3 a 4% dentro da partida | média dos cinco, ou mesma posição |
| usar `1% low` ou `p99` de uma janela do FrameStats (opção de Debug, padrão 4 s; 5 s até 2026-11-12) | é um quadro só | cauda sobre o trecho jogado inteiro, sem carga (`AGENTS.md` 7, item 0); mediana e p95 da janela inteira |
| comparar FPS com as estatísticas ligadas com FPS de jogador | as estatísticas custam até ~0,5 FPS no FE | perfil `play` quando a meta está no limite |
| confiar num contador sem olhar a ordem de grandeza | `buffer downloads queued` dá ~2^64 bytes no FE | número impossível invalida a linha; reporte (P5) |

**O que as métricas não veem hoje (não conclua nada sobre isto pelo log):** qual thread do jogo é o limite; o que há
dentro do `other busy`; o tempo da GPU. Itens P2, P3 e P6 da seção 4.

## 1. Por que este doc existe (usuário, 2026-11-10)

"Custo dentro do orçamento vezes custo dentro do orçamento é como juros compostos." Cada item do projeto foi medido contra
o **pai dele**, e cada um passou. Ninguém somava. A praça do FE estava em 20–21 FPS "há várias rodadas"
(`back-thread-split-plan.md`), a âncora de hoje dá 20,2 e o `dev` dá 19,4. Daqui em diante o custo de um item é lançado
contra uma **âncora fixa** e o que conta é o saldo.

## 2. Âncoras e saldo

**Regras (resumo; o texto que vale é o de `AGENTS.md` 4):** a unidade é tempo de quadro (ou FPS) na cena e no perfil da
âncora, com os draws por quadro iguais; teto de 5% por item e de 10% no saldo; a âncora só sobe (um `dev` validado mais
rápido passa a ser a âncora); quando uma correção muda o trabalho da cena (draws por quadro), a âncora é medida de novo e a
troca fica registrada aqui; só o usuário rebaixa uma âncora.

### FE, praça, perfil `base` (com `EDEN_BACK_THREAD_STATS=1`)

Âncora: **`c95aa82`**, medida em 2026-11-10, duas partidas alternadas com o `dev` (`docs/logs/2026-11-10-pai-alcance-8dc7044/`
e o zip `vibeden-logs-20261110-092030`). O que veio antes dela não tem medida comparável no mesmo dia; a conta começa aqui.

| Estado | FPS (duas partidas) | Quadro médio | Draws por quadro | Trás ocupada por quadro | Espera pelo jogo por quadro | Saldo |
| --- | --- | --- | --- | --- | --- | --- |
| âncora `c95aa82` | 20,28 · 20,15 | 49,5 ms | 3.765–3.776 | 41,0 ms | 8,6 ms | — |
| `dev` `8dc7044` | 19,52 · 19,32 | 51,5 ms | 3.773–3.774 | 42,2 ms | 9,5 ms | **−4,0% em FPS** (+4,1% em tempo de quadro) |

**Leitura de 2026-11-14, `dev` `547225b`, uma partida, sem a âncora no mesmo dia** (`docs/logs/2026-11-14-fe-547225b/`,
partida `120613`, `base`). O usuário decidiu não repetir a âncora ("meu PC não mudou"); pela regra (`AGENTS.md` 4) isso
**não atualiza o saldo**, que pede os dois braços no mesmo dia (o nível do dia varia ~3,5%). O que a partida mostra:

| Estado | FPS | Quadro médio | Draws por quadro | Trás ocupada por quadro | Trás por draw |
| --- | --- | --- | --- | --- | --- |
| âncora `c95aa82` (2026-11-10) | 20,28 · 20,15 | 49,5 ms | 3.765–3.776 | 41,0 ms | — |
| `dev` `547225b` (2026-11-14) | 20,14 | 49,7 ms | 3.735 | 41,0 ms | 10,99 µs |

Contra a média da âncora de quatro dias antes: −0,4% em FPS, +0,4% em tempo de quadro, com 1% menos draws por quadro
(fora do ±0,2% que torna duas partidas comparáveis). **Não foi demonstrada regressão; a medida não distingue nada abaixo
da variação de dia.** É o primeiro FE com a fase 2 de M17, a ordem das escritas de compute, R1 a R7, os níveis das
estatísticas e a leitura `TryRead` (`gpu-contract-inventory.md` 7.9.61): o suspeito declarado lá não aparece (10,99 µs
por draw, contra 11,6 a 11,7 das partidas de 2026-11-11). O saldo registrado continua o de 2026-11-10 (−4,0%).

**Saldo de 2026-11-14, com a âncora no mesmo dia** (o usuário rodou a âncora 11 minutos depois da partida do `dev`;
mesma pasta, partida `121720`, árvore `Pai`). Substitui a leitura do parágrafo acima, que comparava com a âncora de
outro dia:

| Braço | FPS | Quadro médio | Draws por quadro | Trás ocupada por quadro | Trás por draw | Espera pelo jogo por quadro |
| --- | --- | --- | --- | --- | --- | --- |
| âncora `c95aa82` (`121720`) | 20,87 | 47,9 ms | 3.718 | 39,5 ms | 10,63 µs | 8,5 ms |
| `dev` `547225b` (`120613`) | 20,14 | 49,7 ms | 3.735 | 41,0 ms | 10,99 µs | 8,8 ms |

**Saldo: −3,5% em FPS (+3,8% em tempo de quadro), dentro do teto de 10%.** Grau: medido, **uma partida por braço**, ordem
`dev` e depois âncora; os draws por quadro diferem 0,5% (fora do ±0,2% de partidas idênticas; ruído entre partidas no FE
±0,5%). Onde está: na thread de trás (+1,5 ms ocupada por quadro, +3,4% por draw); a espera pelo jogo é a mesma. É o
mesmo tamanho do saldo de 2026-11-10 (−4,0%): **o que entrou desde então (fase 2 de M17, ordem das escritas de compute,
R1 a R7, CQ2 a CQ5, C-2, P-2a, os níveis das estatísticas, `TryRead`) não mostra custo somado no FE** além do ruído.
**Retirado, com o motivo:** a frase do parágrafo acima de que o suspeito `TryRead` "não aparece" comparava com partidas
de outro dia; o dia de hoje é ~3,5% mais rápido que o de 2026-11-10 (a âncora fez 20,87 contra 20,22), e uma partida
por braço não separa um item de 1%. Vale o saldo, não a atribuição.

**A/B de 2026-11-11, `dev` `42b3a6b` contra `8dc7044`** (pai fixado nele; `docs/logs/2026-11-11-fe-ab-42b3a6b/`; zip
`vibeden-logs-20261110-213705`), ordem pai, `dev`, pai:

| Braço | FPS | Quadro médio | Draws por quadro | Trás ocupada por quadro | Trás por draw |
| --- | --- | --- | --- | --- | --- |
| `8dc7044` | 18,62 · 18,81 | 53,7 · 53,2 ms | 3.768 · 3.780 | 44,1 · 43,7 ms | 11,72 · 11,56 µs |
| `dev` `42b3a6b` | 18,88 | 53,0 ms | 3.752 | 43,5 ms | 11,60 µs |

Não foi demonstrada regressão do `8dc7044` ao `42b3a6b` (S13, S13b, S13c, os dois passos de 7.5-D2, M5): o `dev` ficou
0,4 a 1,4% à frente em FPS, dentro da diferença entre as duas partidas do pai (1,0%). Uma partida no braço `dev` (a outra,
`212103`, não chegou à cena). **O saldo contra a âncora fica em −4,0%**, herdado do `8dc7044`. O nível do dia foi ~3,5%
mais baixo que o de 2026-11-10 nos dois braços (18,7 contra 19,4 no mesmo `8dc7044`): comparação entre dias não vale, só
entre braços alternados. A partida `211858` do `dev`, 15 minutos antes e logo depois de uma do Ocarina, deu 15,7 a 16,2
FPS no patamar: estado da máquina (grau: medido por exclusão, o mesmo binário deu 18,88 depois), e é o tamanho do erro
que uma partida solta pode ter.

**`dev` `f2c2daf`, 2026-11-11, uma partida sem braço antigo no mesmo dia** (`docs/logs/2026-11-11-passo3-f2c2daf/`):
19,2 a 19,7 FPS no patamar, 3.714 a 3.808 draws por quadro, trás 41,4 a 42,7 ms por quadro. Não foi demonstrada piora
desde o `8dc7044`; não atualiza o saldo, que pede a âncora no mesmo dia (`AGENTS.md` 4, regra de 2026-11-11).

Lançamentos entre a âncora e o `dev` (o que tem medida própria):

| Item | Medida | Contra quê | Grau |
| --- | --- | --- | --- |
| alcance escrito provado (7.9.26) | **+3,8% em FPS** (19,42 contra 18,71) | o mesmo `dev` com a prova ignorada | medido, uma partida no braço sem prova |
| o resto do lote junto (7.5, 7.9 com janelas, E1, S10 a S12, O5) | −7,5% em FPS (18,71 contra 20,22) | âncora | medido, por diferença; **nenhum desses itens tem lançamento próprio no mesmo dia** |
| 7.5 e o resto do lote sem o 7.9 | ~−2,5% (19,0–19,6 contra 19,4–20,1) | pai, em 2026-11-09 | medido, uma partida, outro dia (`gpu-contract-inventory.md` 7.9.18) |

**Parado contra andando na mesma partida (`dev` `c572460`, `Bc3`, `Conservative`, partida `180404` de
`docs/logs/2026-11-11-711-passo1-c572460/`; relatórios de 53,7 e 57,7 s parado, 69,8 e 73,8 s andando; uma partida):**

| Por quadro | Parado (48 FPS) | Andando (22 FPS) |
| --- | --- | --- |
| Trás ocupada | 14,5 ms | **38,9 ms** |
| Draws | 612 | **1.794** (×2,9) |
| Reports de oclusão | 322 | **1.738** (×5,4; quase um por draw) |
| `prepare draw` (dentro dele, `resolve`) | 5,4 ms (0,5) | 16,8 ms (**6,2**) |
| `clear` | 1,0 ms | **6,7 ms** |
| `other busy` (sem repartição) | 5,2 ms | 9,1 ms |
| Imagens criadas / envios | 2,0 / 0 | 9,6 / 3,7 |
| Apagadas pelo coletor (acima do esperado + crítico) | 0 | ~6 por quadro (130/s) |
| Draws recusados por falta de pipeline | 13 | 72 |
| Threads do jogo esperando `OnCPUWrite` | 2,0 ms | 16,6 ms |

- **O custo por draw quase não muda (8,8 → 9,4 µs no `prepare draw`): o que muda é o trabalho.** O jogo manda o triplo
  de draws ao andar e quase um report de oclusão por draw. Não se sabe se isso é do jogo (sombras ou sondas refeitas
  quando a câmera se move) ou nosso (resposta de oclusão que impede o jogo de cortar objetos). **Hipótese aberta**; a
  triagem `EDEN_QUERY_SEGMENT_VALUES=1` e o FPS do Fritchii parado e andando na mesma sala decidem.
- **O coletor de texturas trabalha contra nós em `Conservative`:** andando a memória passa do esperado (5,2 contra
  4,7 GiB) e ele apaga ~130 imagens/s, que voltam com envio (51 imagens distintas reenviadas num relatório). É a maior
  parte dos 6,2 ms de `resolve` e parte do `clear`. Na placa de 16 GB do usuário isso é efeito do modo de medida, não
  do jogo: uma partida no modo normal de memória separa os dois.
- Meta (topo deste doc): para 30 FPS a trás precisa caber em ~28 ms por quadro andando; faltam ~11 ms.

**Perfil de CPU só andando (`181030`, terceira partida, `Bc3`, 14,7 s, 87.701 amostras, PDB casado; uma captura):**

| Thread de trás (13,8% do processo, 82% de um núcleo) | % da thread |
| --- | --- |
| Draws (`PrepareDraw`) | 38,4 |
| — dos quais criar imagem e enviar a partir de `FillImageViews` (`JoinImages` → `RefreshContents`) | 7,9 |
| — dos quais achar o pipeline; dentro dele **construir pipeline novo** (`BuildNewGraphicsPipeline`) | 6,6; 4,1 |
| `Clear`, quase todo em **criar o alvo** (`FindRenderTargetView` → `JoinImages`), com envio | 11,7 (10,7; envio 7,3) |
| Compute: dispatch nativo 6,0 e envio em linha 6,8 | 14,1 |
| Laço do anel (`BackLoopImpl` próprio e `Execute` próprio) | 17,5 |
| `Composite`/`TickFrame` (coletor 1,3) | 2,7 |

- **18,6% da thread de trás, andando, é criar imagem e reenviar o conteúdo** (7,9 pelas texturas dos draws e 10,7
  pelos alvos no `clear`): ~7 ms por quadro. Dentro disso, 9,7 pontos são unswizzle na CPU (`SwizzleImpl`), 2,9 a
  leitura da memória do jogo e 2,2 o hash do próprio diagnóstico. Bate com o log (`resolve` 6,2 ms e `clear` 6,7 ms).
  Duas fontes, as duas de 7.10: o coletor apagando em `Conservative` e alvos recriados com outro tamanho (30/s "another
  size" no log, textura 1641x1641 reenviada 7 vezes num relatório: **hipótese** de resolução dinâmica ao andar).
- **4,1% é pipeline novo sendo construído** durante a captura: a cabana ainda compila ao andar.
- Fora da trás: `CPUCore_0` a **91% de um núcleo** (76% no código do jogo, 5% em `GetCNTPCT`): a thread principal do
  jogo está perto do teto e pode virar o limite quando a trás ficar mais barata (o perfil não vê espera). A frente
  (`GPU`) gasta 54% do seu tempo em `Drain`, esperando a trás. Nenhuma thread `ImageTranscode`.

#### Plano do quadro andando do Ocarina (planejador, 2026-11-11; revisão pedida pelo usuário)

**A ordem desta seção foi substituída pelo mapa do topo (2026-11-12).** A tabela de orçamento, os passos P-0 a P-5 e a
definição dos diagnósticos continuam aqui como registro de 2026-11-11, porque o código e `ocarina-walk-design.md` os citam.

**Alvo:** andando, média ≥ 30 FPS, `1% low` ≥ 25 e quedas abaixo de 25 FPS por minuto perto de zero (meta do topo). A
referência (Fritchii, mesma máquina) faz o quadro andando em ~20 ms, pior caso ~25 ms.

**Orçamento medido** (partida `192139`, `dev` `e96dfaa`, `Bc3`, memória `Aggressive`, `discard`; relatórios de 49 e 53 s
parado, 65 a 77 s andando; uma partida; por quadro, na thread de trás):

| Parcela | Parado (47 FPS) | Andando (26 FPS) | O que é |
| --- | --- | --- | --- |
| Criar imagem e enviar (`resolve` + `clear`) | 0,5 + 1,0 ms | **4,1 + 5,1 ms** | sombra de resolução dinâmica recriada e reenviada; 2,3 envios e 6,9 imagens criadas por quadro (7.10.30, 7.10.31) |
| `other busy` | 5,2 ms | **8,1 ms** | laço que consome o anel: ~107 mil escritas de macro por quadro; **sem repartição** |
| Draws, sem `resolve` nem pipeline | 4,6 ms | **7,5 ms** | 612 → 1.444 draws, ~5,2 µs cada |
| Pipeline | 0,4 ms | 2,1 ms | construir pipeline novo ao andar; é também a origem das travadas (7.10.31) |
| Compute e envio em linha | 3,3 ms | 3,6 ms | |
| `Composite` | 0,3 ms | 0,9 ms | |
| **Trás ocupada** | **15,5 ms** | **31,4 ms** | |
| Quadro | 21 ms | 38 ms | a frente espera a trás 26 ms por quadro andando; a trás fica ociosa ~6,5 ms |

**Passos, na ordem.** Cada build leva o diagnóstico que decide o passo seguinte, para não desenhar no escuro.

| Passo | O quê | Tamanho e certeza | Depende de |
| --- | --- | --- | --- |
| **P-0** | Sem código: uma partida do Ocarina com **GPU Clocks em `Normal`** (hoje `Boost`), mesmo roteiro | **feito** (`gpu-contract-inventory.md` 7.10.32): criações de 6,9 para 1,9 por quadro, trás de 31,4 para 24,2 ms, média andando de 25,7 para 31,9 FPS, quedas acima de 40 ms de 617 para 266 por minuto. O relógio comanda a criação; `Normal` fica como contorno | — |
| **P-1** | Porte próprio do relógio de GPU em nanossegundos para canal nativo (zortos `2940d9fab`, `01ee235c1`; `gpu-contract-inventory.md` 7.10.31), como política L4 com o legado selecionável. No mesmo build, o lote de diagnóstico **D1 a D3** | código pequeno (cabeçalho puro com teste); ganho possível: até ~8 ms por quadro se a criação cair ao nível do Fritchii (**hipótese**); risco: muda o tempo que FE, Bananza e Pokopia leem (todos nativos): A/B neles | desenho curto, revisor, codador |
| **P-2** | Envio pulado no que sobrar: cópia de alias que cobre (Eglantine `7795aac2a`) e/ou a regra do clear para o motivo que D1 mostrar | médio; contrato (`JoinImages`) | dados de D1 na rodada de P-1 |
| **P-3** | Travadas (`1% low`): S13d (as formas recusadas: 57 draws por quadro sem pipeline e 40 dos 51 erros da partida) e tradução fora da thread de trás | S13d já é prioridade pela regra de imagem errada (`AGENTS.md` 1); o resto pede D2 | dados de D2 |
| **P-4** | `other busy`: não mandar pelo anel escrita de registrador que repete o valor (item 9 de 6; `split_batch` do Fritchii) | até alguns ms por quadro, parado também; **sem medida hoje** | dados de D3 |
| **P-5** | Custo por draw e esperas: itens `c7e807d`/`079941f` (6.1), 8 e 3 (6) | 7,5 ms em draws e 8,6 ms de espera das threads do jogo em `OnCPUWrite` por quadro | depois de P-1 a P-4, com perfil novo |

**Lote de diagnóstico (sob `BackStats::Enabled()`, commits próprios):**
- **D1, por que a imagem nova foi enviada:** para imagem nova de 1 MiB ou mais, contadores por motivo e bytes: caminho
  (clear ou textura), veredito do clear **por tipo de formato** (cor, profundidade), quantas tinham cópia de alias e
  quantas dessas a cobririam inteira; e os **tamanhos distintos** criados no intervalo no endereço mais recriado (mínimo,
  máximo, quantos). Decide P-2 e confirma ou derruba a hipótese do relógio.
- **D2, o pior quadro do intervalo:** duração e o que havia nele: pipelines construídos e traduções (quantos, ms),
  envios (ms), imagens criadas, esperas. Decide P-3.
- **D3, repartição do `other busy`** (P3 da seção 4): escritas de macro por quadro e quantas repetem o valor que o
  registrador já tem; tempo por classe de método fora de draw. Decide P-4.

**O que os dados de hoje não dizem (e o que os traria):**
1. Por que o alvo `D32_FLOAT` da sombra não é coberto pelo clear, e se uma cópia de alias o cobriria: **D1**.
2. Se, aqui, a oscilação vem do relógio: **P-0** e os tamanhos de D1.
3. O que há no `other busy`: **D3**.
4. O que há nos quadros longos sem linha no log (3 de 8): **D2**.
5. Quanto a thread de trás do Fritchii gasta por quadro e se a thread principal do jogo é limite lá: um perfil de CPU
   do Fritchii andando (`diagsession_json.py --process <executável>`; sem PDB, só nomes de thread e uso de CPU).
6. Se o triplo de draws ao andar é do jogo (o Fritchii também cai, de 60 para ~50): só uma captura de quadro diria;
   não é necessário agora.
7. Como FE, Bananza e Pokopia reagem ao relógio novo: a rodada de P-1.

**P-3 refinado (2026-11-11, pergunta do usuário: "é construção de shader ou uso?"). É construção, e de shader que
acaba recusado:**
- **Verificado no perfil `181030`:** `BuildNewGraphicsPipeline` → `CreateGraphicsPipeline` → `Shader::Maxwell::
  TranslateProgram` roda **na thread de trás** e leva 4,1% dela na captura (3,5 pontos só na tradução, ~0,5 s em 14,7 s).
- **Verificado no código (`vk_pipeline_cache.cpp`):** o pipeline que falha não vai para o cache em disco
  (`CreateGraphicsPipeline()`: `if (!pipeline || ...) return pipeline;` antes de `SerializeGraphicsPipeline`); na sessão
  a falha fica guardada só **por chave** (`graphics_cache.emplace(graphics_key, ...)` com ponteiro nulo), e a chave
  inclui o estado fixo: o mesmo programa recusado é traduzido de novo a cada combinação de estado e a cada partida.
- **Medido nos logs:** `Total Pipeline Count: 1183` nas três partidas de hoje (`180404`, `191910`, `192139`): nenhuma
  sessão acrescentou pipeline ao cache. Cada uma repete 43 a 51 erros de `CreateGraphicsPipeline` nos mesmos momentos;
  40 de 51 são a forma A do handle em tabela (S13d: 54 programas, todos comparação de profundidade, as sombras).
- **Consequência:** andar pela cabana muitas vezes não ajuda; os shaders que funcionam já vêm do cache antes do jogo,
  e os que travam são os que o tradutor recusa. Duas saídas, não excludentes: **S13d** (traduzir a forma A: tira a
  travada, grava no cache e desenha as sombras que hoje faltam) e, mais barato, **lembrar a recusa por programa** (na
  sessão e em disco, sob o sal do tradutor), para que um programa recusado não custe uma tradução por estado e por
  partida. Falta medir: milissegundos por tentativa recusada e quantos programas distintos estão atrás dos 51 erros (D2).

**Orçamento depois de P-0 (`200155`, `GPU Clocks` em `Normal`, andando a 32 FPS; por quadro):** trás ocupada 24,2 ms:
`other busy` 7,7; draws sem `resolve` nem pipeline 7,0; compute e envio em linha 3,5; `resolve` 2,2; `clear` 2,0;
pipeline 0,9. A memória de textura chega ao teto do modo `Aggressive` em ~20 s andando (P-2b). As duas maiores
parcelas passam a ser P-4 e P-5.

**Conta de expectativa (não é promessa):** se P-1 e P-2 tirarem a criação e o envio (~8 ms) o quadro andando vai a
~30 ms (33 FPS). Para os ~20 ms da referência faltam P-4 e P-5 e a serialização entre frente e trás, que não tem medida
própria.

**Referência externa, parado e andando (usuário, 2026-11-11, duas imagens da mesma cabana; Fritchii v5.7, com "Preparing
shaders 37%" ainda rodando):** parado **60 FPS** (quadro de 16,31 ms, no limite de 60: a folga não aparece); andando **46 a 54
FPS na maior parte do tempo, nunca abaixo de 42** (usuário: a imagem pegou o ponto mais baixo, 24,66 ms). Lá o quadro também cresce ao andar (2 a 8 ms sobre o limite de 60; a folga parado não aparece): o trabalho a mais é, ao menos em parte,
**do jogo**, não um defeito nosso de oclusão (a hipótese de "resposta de oclusão que impede o corte" perde força; a
triagem `EDEN_QUERY_SEGMENT_VALUES=1` deixa de ser prioritária). A diferença está no custo: o nosso quadro vai de 20,9
para 45,4 ms (+24,5 ms) e o deles fica em 18,5 a 21,7 ms, com pior caso de 24,7 ms. O alvo andando é o deles: ~20 ms, pior caso ~25 ms.

**Referência externa (usuário, 2026-11-10, uma imagem):** o Fritchii v5.7 na praça do FE marca **15 FPS** (quadro de
68,5 ms) na mesma máquina; o nosso `dev` faz ~19,4 e a âncora ~20,2. Uma leitura do contador da janela, sem os nossos
contadores e sem garantia de mesmo ponto da praça: serve de ordem de grandeza. Diz que as otimizações deles (seção 6)
foram medidas no Ocarina e não se transferem sozinhas para o FE, e que o nosso caminho do FE já está à frente.

Leitura: o saldo está em 4,0% dos 10%. Sem o ganho do alcance provado estaria em 7,5%. O lote passou porque cada peça foi
olhada sozinha; é o efeito de que o usuário fala.

### Ocarina, cena 3D depois do save, andando

Sem âncora de FPS: o caminho andado não se repete entre partidas, e o pai `c95aa82` não chega à cena. O que se registra são
razões que não dependem do caminho, do `dev` `8dc7044` (`20261110-092024`, janela de 124 a 148 s, 6,85 FPS):

| Razão | Valor |
| --- | --- |
| trás ocupada | 95,5% do tempo; 139 de 146 ms por quadro |
| trás por draw | 52,4 µs (no FE, 11,2 µs) |
| `PrepareCounter` (segmentos de oclusão) | 41,7% do tempo; 60,9 ms por quadro; ~23 µs por pacote, um pacote por draw |
| `other busy` (métodos fora de draws, sem repartição) | 34,0% do tempo; ~50 ms por quadro |
| draws recusados por falta de pipeline | 27% dos draws |

**`dev` `fe5aea3`, com S13, S13b e os dois passos de 7.5-D2 (uma partida, `20261110-182916`):** 0,3 FPS, 139 draws/s,
7.145 µs da trás por draw; `query prepare` 0,2% (o custo de oclusão sumiu do topo, mas a cena não anda o bastante para
medir os passos); o custo é o bind da tabela de texturas (`native-shader-gaps.md` S13.23). Não serve de âncora.

**Primeira âncora provisória do Ocarina: `dev` `42b3a6b` (2026-11-11, uma partida, `20261110-211430`, andando e girando a
câmera na cabana inicial):** 14,6 a 15,2 FPS; 1.122 a 1.369 draws por quadro; trás ocupada 86 a 90%, ~50 µs por draw;
`query prepare` 13 a 18%; `other busy` 21 a 29%. Provisória porque o caminho na cena não é reproduzível e 5% dos draws ainda
são recusados (o trabalho da cena vai mudar com o S13d). O alvo continua sendo a referência abaixo.

**Referência externa (usuário, 2026-11-10, uma imagem):** o Fritchii v5.7 roda a mesma sala do Ocarina a **43 FPS**
(quadro de 23,5 ms) na máquina do usuário, compilando shaders em segundo plano ("Building: 1 shader(s)", "Preparing shaders
5%"), sem tela preta longa. Não é âncora nossa (outro emulador, sem os nossos contadores), mas fixa duas coisas: a máquina
aguenta a cena a mais de 40 FPS, e a carga não precisa bloquear. É o alvo de "jogável" para a meta 2. O Fritchii está na
lista de forks de referência (`AGENTS.md` 4): o que ele faz diferente na carga de shaders e no caminho de oclusão é
consulta permitida, e a primeira a fazer se a nossa segunda partida continuar lenta.

#### Parado na saída da cabana: o quadro fechado por thread (planejador, 2026-11-12; build `23e3908`; uma partida e uma captura)

Partida `084755`, perfil `base`, `Bc3`, memória `Aggressive`, `GPU Clocks` em `Normal`, `force_max_clock` ligado, em
`docs/logs/2026-11-12-saida-cabana-23e3908/`, com o perfil de CPU da mesma partida (10,5 s, 67.184 amostras, PDB casado).
Roteiro (usuário): carga do save e **parado na frente da saída da cabana** até o fim. As partidas "parado" anteriores
(42 a 48 FPS) eram viradas para trás da cabana: outra vista, ~600 draws por quadro. Esta vista dá ~1.980 draws por
quadro sem andar: é o primeiro ponto pesado **reproduzível** do Ocarina, e serve de ponto de medida daqui em diante.

**Trechos (tempo do log; medido):** até 47 s, menu e carga (19 draws por quadro; não é cena). De 55 a 76 s, aquecimento:
os envios e as imagens reenviadas caem a zero e o FPS sobe de 16 a 27. **De 79,4 a 87,4 s, patamar: 28,3 FPS**, mediana
35,2 ms, p95 38,8, p99 41,6, `1% low` 22,6 (2 quadros), 52 quadros por minuto acima de 40 ms e nenhum acima de 50. De
~88 a 100 s, 22,7 FPS com o mesmo trabalho por quadro (1.945 draws; o tempo da trás por draw sobe 34% sem nenhum contador
mudar); depois, 26,2 FPS até o fim. **Quando foi a captura (revisto duas vezes):** o usuário
gravou ~10 s de perfil e não tem certeza de quando. Pelo CSV em meios segundos, a queda tem bordas nítidas: de 27 a 28
FPS para 22 a 23 **aos 86,5 s** e de volta **aos 101,2 s** do log (14,7 s), com o mesmo trabalho por quadro e tudo mais
lento por unidade. Bordas assim pedem um evento que liga e desliga, não temperatura nem cena: **a captura (10,5 s
gravados, mais o início e o fim do coletor) é a explicação mais provável (hipótese)**. Se for, gravar o perfil custa
~20% do FPS e os tempos absolutos do perfil são de uma CPU mais lenta; os percentuais valem. Depois da queda o nível
fica em 26,2, não volta aos 28,3 (sem explicação). Roteiro, pelo usuário e pelos contadores: carga até ~53 s; andando
até a saída, com envios de imagem até ~75 s; parado daí em diante. **O patamar parado sem captura é de 75 a 86,5 s, ~28
FPS**; o "~23" que o usuário viu na tela bate com o trecho da queda. O quadro é lento por inteiro e
sem travada: para a média de 30 faltam ~2 ms; para o `1% low` de 25, ~1,6 ms no p99.

**Orçamento do patamar, por quadro de 35,4 ms (relatórios de 79,7 e 83,8 s; medido, uma partida):**

| Thread | Parcela | ms por quadro |
| --- | --- | --- |
| frente (`GPU`) | esperando a trás em drenos: `semaphore acquire` 11,5 (108 drenos de 106 µs), `macro memory` 9,2 (900 drenos de 10 µs), `native acquire` 0,3 | 21,0 |
| frente | esperando a GPU do host em `ReleaseFences(true)`, antes de suspender o canal num semáforo não satisfeito (6,9 vezes por quadro, 0,80 ms cada) | **5,6** |
| frente | trabalho próprio: listas, macros, envio ao anel | 8,8 |
| frente | esperando o jogo mandar | **0,0** |
| trás | ocupada: `prepare draw` 11,2 (1.980 draws de 5,65 µs); `other busy` 10,6 (127,6 mil escritas de macro); inline upload 2,9; compute 2,0 (137 dispatches); clear 0,4; composite 0,15 | 27,3 |
| trás | ociosa | 8,1 |

1. **O limite é a cadeia de comandos, não a CPU do jogo (medido).** A frente nunca espera o jogo (0 vezes por segundo nos
   11 relatórios de 71,7 s em diante; o contador está vivo: no menu ele dá 110% de um segundo e no aquecimento ainda
   marca 2 a 30 ms/s). Responde a dúvida do perfil `181030`
   ("a thread principal pode virar o limite"): hoje não é. Os núcleos do jogo aparecem cheios no perfil (`CPUCore_0`
   94% de um núcleo, `CPUCore_4` e `_5` ~80%, os seis somam 3,9 núcleos, 3,0 em código do jogo), mas isso não segura
   a frente. No `CPUCore_0`, 10,5% é `GetCNTPCT` e 10,4% é leitura pelo caminho lento (`Read32` →
   `HandleRasterizerDownload`): cara de espera ativa sobre uma palavra que a GPU escreve (**hipótese**; o perfil não tem
   símbolo do jogo). Se for, parte desses núcleos gira à toa e disputa núcleo físico com as threads da GPU (8 núcleos
   físicos; na captura, ~9,5 lógicos ocupados: o processo 6,4, `System` 1,1 e o resto outros programas e o gravador):
   não medido.
2. **A conta fecha: quadro = frente própria + trás ocupada + espera de fence − sobreposição** = 8,8 + 27,3 + 5,6 − 6,3 =
   35,4 ms. A trás ociosa (8,1) é exatamente a espera de fence (5,6) mais o trecho em que a frente trabalha sozinha
   (2,5). É a medida que faltava da serialização (`ocarina-walk-design.md` 6): **dos 21 ms de "frente esperando a trás",
   só ~2,5 ms são perda de paralelismo; o resto é o tempo de trabalho da trás.** Tirar todos os drenos renderia no
   máximo esses 2,5 ms. Os 9 mil a 25 mil drenos de `macro memory` por segundo assustam pelo número e custam pouco.
3. **A espera de fence é a maior parcela removível: 5,6 ms por quadro, 16% do quadro (medido).** Em
   `Puller::ProcessSemaphoreTriggerMethod` (`engines/puller.cpp`), o acquire nativo que continua não satisfeito depois do
   dreno chama `rasterizer->ReleaseFences(true)`, que cria um fence e bloqueia a frente até a GPU do host passar por
   tudo o que foi submetido (`FenceManager::WaitPendingFences`), e só então suspende o canal. Com a trás já drenada, as
   duas threads ficam paradas. No patamar: 185 a 197 vezes por segundo, 147 a 160 ms/s, e **nenhuma vez o semáforo
   ficou pronto depois disso** ("ready after releasing fences 0/s" nos 22 relatórios da partida). Nas 21 partidas do
   Ocarina guardadas em `docs/logs/`, a soma desse campo é 5 em 406 relatórios com mais de 20 suspensões por segundo;
   no FE não há suspensão (0/s). **O que a espera entrega além do semáforo não foi medido:** ela também faz chegar à memória do jogo os
   downloads pendentes (75 MiB/s em `PopAsyncBuffers`), que as leituras de macro e o próprio jogo podem estar usando.
   Por isso não é "desperdício" demonstrado: é o candidato a medir primeiro.
   **Referência (lida no código, tag `fritchii-v5.8.4`, `4f5c531`, `engines/puller.cpp`; grau: leitura, nada medido
   aqui, padrões das chaves não conferidos):** lá esse mesmo trecho ganhou três mecanismos. `ReleaseFences` pula a
   espera quando o gerenciador de fences está "quieto" (sem download, query, operação nem fence pendente; EXP3 no
   código; pela descrição é o `0d8c7444` do item 5 da seção 6: "~2.350 drenos/s, ~280 ms/s da frente"); `ReleaseFencesForReadable` espera só até os escritores
   da palavra (EXP12); e o `AcquireLearning` suspende direto o endereço cujos últimos 32 acquires suspenderam ("always
   safe, the drain told it nothing").
4. **Metade dos acquires já estava satisfeita antes do dreno (medido):** 1.580 de 3.090 por segundo (51%; "before the
   drain: ready"). A referência responde esses sem drenar (`GequalMetWithoutDrain`: "the word only grows"; comentário de
   lá: "Ocarina drained ~2,200 acquires a second that were met at once"). O ganho aqui cabe dentro dos 2,5 ms do item
   2: vem depois do item 3.
5. **A premissa do P-4 caiu (verificado no código e medido).** (a) A frente **já descarta** a escrita sem efeito que
   repete o valor: `Maxwell3D::FrontWrite` (`engines/maxwell_3d.cpp`) retorna antes do anel quando o método não está na
   `execution_mask`, o registrador e a sombra já têm o valor e não há laço de instância pendente; o código vem do commit
   do split (`141c986b`). O D3 conta o que a trás **aplica**, depois desse filtro. (b) Os dez métodos que mais repetem
   são todos **gatilhos**, pelo mapa de `engines/maxwell_3d.h`: `0x585` `draw.end`, `0x586` `draw.begin`, `0x35e`
   `vertex_buffer.count`, `0x5f7` e `0x5f8` `index_buffer.first` e `.count`, `0x8e4` e `0x8e5` dados de constant
   buffer, `0x6c3` `report_semaphore.query`, `0x54c` `clear_report_value`, `0x904` `bind_groups`. Somam 91% das
   repetições (1,33 de 1,46 milhão por segundo na `084755`). Sobra no máximo ~4% das escritas de macro para descartar.
   **"Não mandar a escrita que repete o valor" não paga.** O `other busy` é volume: 60 a 80 ns por entrada do anel vezes
   128 mil escritas de macro por quadro. ~~O laço `BackLoopImpl` e o `Execute` próprios são 21,6% da thread de trás no
   perfil.~~ **Retirado em 8.3:** quase todo o tempo próprio de `BackLoopImpl` é o spin da trás ociosa (`slept 0%` no log);
   o volume continua, a prova pelo perfil não.
6. **O que há nesse volume: sete pares `draw.begin`/`draw.end` para cada draw que chega ao rasterizador (medido).** No
   patamar são 392 mil `draw.end` por segundo contra 56 mil draws: **336 mil pares por segundo, 11,9 mil por quadro, não
   viram draw**. Não é laço de instância: 99,1% dos `draw.begin` repetem o valor do anterior (supondo um begin por end; o
   D3 só conta as repetições), e o laço alterna `First` e `Subsequent`. Em modo geral cada `draw.end` chama `DrawManager::ProcessDraw` (`engines/draw_manager.cpp`),
   que para título nativo retorna cedo com `count` zero (ou `instance_count` zero, condição falsa ou execução falhada).
   ~~Hipótese preferida: são os objetos cortados pelo compute de culling.~~ **Retirado na segunda leitura (abaixo,
   item R2):** o argumento contra o laço de instância estava errado; as duas hipóteses ficam abertas. Cada par vazio custa pelo menos
   três entradas no anel (begin, count, end): 1,0 de 3,0 milhões de escritas de macro aplicadas por segundo, um terço do
   `other busy`, mais o trabalho da macro na frente. O destino do par (instância acumulada ou retorno cedo) não tem contador (o que existe,
   `skipped_draws`, é de `EDEN_TEXTURE_TABLE_STATS` e só conta condição falsa). A referência manda "pares em blocos"
   (`split_batch`, `ocarina-walk-design.md` 5): é o desenho que sobra para o P-4.
7. **Parado, o que P-2 e P-3 atacam não aparece (medido no perfil, percentual da thread de trás, 85% de um núcleo):**
   laço do anel 21,6 (quase todo spin da trás ociosa, 8.3); draws 37,0 (dentro de `ConfigureImpl` 26,3: buffers 14,4, texturas e handles 7,0; `FlushCaching`
   4,0; achar o pipeline 2,6); outros métodos do 3D 14,2 (report de oclusão 3,2; `ProcessDirtyRegisters` 2,8;
   renderização condicional 2,0; clear 1,6); compute 16,3 (inline upload 8,3; dispatch nativo 7,8). **Zero criação de
   imagem, zero envio, zero pipeline novo** (andando eram 18,6% e 4,1%). Este é o piso da vista: com P-2 e o S13d
   prontos, andar por aqui não passa dos ~28 FPS de parado. A meta de 30 nesta vista depende dos itens 3, 6 e do custo
   por draw (P-5).
8. **Fora da cadeia, no perfil:** a thread `Vulkan::TurboMode::Run` (`force_max_clock`) usa 22% de um núcleo, quase tudo
   no driver, e submete um compute em laço por um **segundo dispositivo** na mesma placa enquanto o jogo submete. Numa
   placa de mesa isso não deveria ajudar, e pode alongar cada espera de fence do item 3 (**hipótese**, sem medida; nas
   capturas do Fritchii a opção estava desligada, `ocarina-walk-design.md` 7). Três threads `bsdsocket` somam 29% de
   um núcleo em laço de serviço (observação, sem item). A frente gasta 32% de um núcleo girando em `GpuSplit::Drain`.

**Proposta de ordem para esta vista (planejador; nada disto tem desenho):**

| # | O quê | Tamanho possível | Classe e próximo passo |
| --- | --- | --- | --- |
| C-R | sem código: a referência na mesma vista com `EDEN_NX2_GPU_PROFILE=1` (terceira leitura) | decide se a meta de 2× é custo ou trabalho | rodada do usuário, uma partida; vem antes de tudo |
| C-00 | sem código: a mesma vista com o perfil `play` (sem `EDEN_BACK_THREAD_STATS`), alternando com `base` (segunda leitura, R1) | diz o FPS real da vista e o custo do diagnóstico | rodada do usuário, duas partidas por braço; vem antes de tudo |
| C-0 | sem código: a mesma vista com `Force maximum clocks` desligado, alternando com ligado | desconhecido; mede o item 8 e o tempo por espera de fence (0,80 ms) | rodada do usuário, duas partidas por braço |
| C-1 | não bloquear a frente em `ReleaseFences(true)` quando a espera não pode mudar a resposta | até 5,6 ms por quadro (35,4 → ~29,8 ms, ~33,5 FPS; **teto, hipótese**) | contrato (semântica do acquire e ordem dos fences); antes do desenho, um contador: bytes de download que cada espera forçada entrega e se alguém os lê antes do próximo fence natural; ler o EXP3 e o EXP12 da referência (`engines/puller.cpp`, `fence_manager.h`) |
| C-2 | P-4 refeito: o par `draw.begin`/`draw.end` que não vira draw sozinho, barato (instâncias acumuladas na frente ou par vazio resolvido na frente, conforme D4) | de ~1/3 a ~2/5 do `other busy` (3,5 a 4,4 ms) mais parte da frente; **hipótese** | diagnóstico localizado primeiro (D4, especificado em R2); o desenho é contrato (comandos exatos, `AGENTS.md` 4) |
| C-3 | acquire satisfeito sem dreno; acquire que só outro canal pode satisfazer suspenso sem dreno (R3) | dentro dos 2,5 ms de sobreposição perdida, mais o que C-1 não pegar | contrato; junto com C-1 no mesmo desenho (R3) |
| C-4 | P-5: custo por draw (5,65 µs; buffers são 39% do draw no perfil) | 11,2 ms por quadro é a maior parcela da trás | perfil sem a captura junto; candidatos em `ocarina-walk-design.md` 6 |

**Segunda leitura, por outros ângulos (planejador, 2026-11-12, pedido do usuário; mesma partida e captura; nada
rodado de novo no Windows).** Refeita contra o código, contra as outras partidas de `docs/logs/` e contra as próprias
medidas, à procura do que a primeira leitura deixou passar. Duas correções (R1, R2), o resto reforça ou refina.

- **R1. O próprio diagnóstico pesa na thread que limita, e o 28,3 FPS é com ele ligado (hipótese, estimada; não
  medida).** Com `EDEN_BACK_THREAD_STATS=1`, `GpuSplit::BackLoopImpl` lê `__rdtsc` a cada entrada do anel (4,5 milhões
  por segundo nesta vista) e o D3 faz um ou dois `fetch_add` atômicos em contadores compartilhados a cada escrita de
  registrador aplicada (`BackStats::NoteRegisterWrite`, 3,4 milhões por segundo), fora os ~26 spans por draw. Pelo
  custo típico dessas instruções, ~8% a 10% do segundo da thread de trás, **~3 ms por quadro**, e a trás é o caminho
  crítico. Indício: o `other busy` por escrita de macro foi de ~75 ns (`e96dfaa`, antes do D3) para ~82 ns
  (`2258780`) e ~90 ns (`23e3908`), mas as cenas diferem. No FE a regra de 0 dizia "até ~0,5 FPS"; o Ocarina passa
  cinco vezes mais entradas pelo anel por quadro. **Consequência:** "faltam ~2 ms para 30" (primeira leitura) não
  está demonstrado nem desmentido: a vista pode já estar perto de 30 sem as estatísticas. Pede C-00. O orçamento por
  parcela (a tabela acima) continua valendo em proporção, mas inclui esse custo, quase todo dentro do `other busy`.
- **R2. Os pares `draw.begin`/`draw.end` podem ser instâncias, não objetos cortados (correção).** A primeira leitura
  descartou o laço de instância porque "o laço alterna `First` e `Subsequent`". Errado: num laço de N instâncias o
  primeiro `draw.begin` é `First` e os N−1 seguintes são `Subsequent` com o mesmo valor, que repetem entre si; com
  grupos de ~400 instâncias a repetição passa de 99%. Os dados não decidem, mas há dois indícios a favor das
  instâncias: (a) no perfil, draws saem pelo caminho diferido (`ProcessDirtyRegisters` → `DrawDeferred` → `DrawEnd`):
  0,57% da thread de trás contra 37,16% pelo `draw.end` direto, ~1,5% dos draws, ~30 grupos por quadro (com custo
  por draw igual, ~400 pares por grupo); (b) os pares a mais escrevem `vertex_buffer.count` (290 mil repetições por
  segundo), e os draws comuns são indexados (`index_buffer.count`, 65 mil, perto dos 56 mil draws). Grama e
  partículas numa vista para fora da cabana desenhadas por laço de instância bateriam com isso. **Se forem
  instâncias, os pares são trabalho necessário** e o caminho é acumular o laço na frente e mandar um draw de N
  instâncias à trás; se forem cortados, é resolver o par vazio na frente. O custo estimado é o mesmo (3 ou 4 entradas
  do anel por par). **D4 precisa contar:** `draw.end` por modo (geral desenhado, geral com retorno cedo por motivo,
  instância acumulada); instâncias por draw diferido; pares por draw.
- **R3. Os canais que suspendem esperam outro canal, que a frente ainda não leu (verificado no log).** Os acquires
  registrados no log: às 73,9 s o canal 1 pede `11463` com a palavra em `11444` (19 atrás) e retoma 1,3 ms depois; às
  96,8 s, 19 atrás e 1,8 ms. A palavra anda 19 de uma vez: são liberações de outro canal, que a frente só interpreta
  depois de suspender este. Para esses acquires nem o dreno nem a espera de fence podem mudar a resposta, o que
  explica o "ready after releasing fences 0/s". **Suspender sem drenar e sem esperar é seguro por construção** (o
  canal volta a ser consultado, com dreno, em `CanResumeNativeAcquire`; a referência diz o mesmo do seu
  `AcquireLearning`: "always safe, the drain told it nothing"); o custo de errar é só latência. C-1 e C-3 viram um
  desenho só: decidir na frente, antes do dreno, se alguma liberação já enviada ao anel pode satisfazer o acquire.
- **R4. A espera forçada não é só GPU, e ela também submete (verificado no código).** `WaitPendingFences(true)`
  (`fence_manager.h`) cria um fence, faz o worker do Vulkan gravar e submeter o que está pendente e bloqueia até a
  thread de fences processar esse fence. Os 0,80 ms somam a gravação no worker (média de 105 µs do registro à
  submissão), a GPU terminando a fila e a thread de fences acordando. O "Wait(tick) on other threads" (216 por
  segundo, 0,83 ms cada) tem o perfil dessa thread esperando (atribuição não conferida). **Ao tirar a espera, a
  submissão tem de ficar**: sem ela, trabalho pendente que um guest espera ficaria parado até o próximo flush.
- **R5. A GPU do host não aparece como limite (hipótese forte).** Sete vezes por quadro a espera forçada esvazia a
  fila e a GPU termina tudo em ~0,8 ms, contando o worker. Uma GPU saturada daria esperas longas. Ela fica ociosa
  nessas sete janelas; o uso não foi anotado.
- **R6. A serialização de 2,5 ms está confirmada por outra medida.** Os 66,6 mil episódios de trás ociosa por segundo
  (3,3 µs em média) somam os 22% de ociosidade. O "drain end to next publish" de 6,9 µs é quase todo a espera de fence
  (190 esperas de 0,8 ms divididas por 25,9 mil drenos dão 5,9 µs); sobra ~1 µs por dreno. A latência de acordar (8,5
  e 9,2 µs) só vale para quem dormiu: 3% dos drenos da frente e 0,3% dos episódios da trás. Nenhum custo escondido na
  passagem.
- **R7. "Trabalho próprio da frente, 8,8 ms" é teto.** É o tempo que a frente não passa em dreno nem em espera de
  fence; inclui esperas de lock. O log tem 74 a 77 ms/s de espera em locks "other" (2,6 a 2,7 ms por quadro) sem
  atribuição por thread; se forem da frente, o trabalho dela é ~6 ms. No perfil (103 a 114 s, ~26 FPS) a frente aparece só 58% em CPU contra
  ~84% esperados pelo log (100% menos a espera de fence, que dorme): ~26% do tempo dela fora de CPU sem explicação
  (sono em dreno longo ou espera de lock). Não muda a conta do quadro, que se fecha pela ociosidade
  da trás.
- **R8. O retrato vale para as outras partidas recentes, andando também (medido).** Nos relatórios acima de 30 mil
  draws/s de `200155` (`e96dfaa`), `220051` (`2258780`), `063707` (`d89f3c5`) e `083604` (`23e3908`): trás ocupada 54%
  a 83%, espera de fence 102 a 356 ms/s, dreno de semáforo 186 a 299 ms/s. A espera de fence (C-1) pesa andando tanto
  quanto parado.
- **R9. O S13d acrescenta trabalho nesta vista.** Hoje 1.687 draws por segundo são recusados por falta de pipeline
  (~60 por quadro); com as sombras traduzidas eles passam a custar ~0,3 ms por quadro na trás, mais o que os
  programas de sombra pedirem. A vista não fica mais rápida com o S13d.
- **Mantido depois da segunda leitura:** o limite é a cadeia de comandos (a frente não espera o jogo; R5 tira a GPU);
  a espera de fence é a maior parcela removível; os drenos custam ~2,5 ms de sobreposição; a premissa antiga do P-4 caiu
  (a frente já descarta a repetição sem efeito, verificado).
- **Fora do escopo, deixado como pergunta:** a macro lê a memória do jogo 22 mil vezes por segundo depois de um dreno
  (`FrontRunMacro`, "indirect draw arguments a culling dispatch wrote"); o dreno garante que a trás gravou o dispatch,
  não que a GPU o executou. Com 12 µs por dreno não há espera de GPU nessas leituras. Se a macro lê argumentos que a
  GPU escreve, ou ela lê dado velho ou o caminho de `ReadBlock` resolve a coerência de outra forma; não conferido.

**Terceira leitura: a meta é o dobro, e o dobro não cabe neste trabalho por quadro (planejador, 2026-11-12; usuário:
"mesmo com estatísticas o fps é pra tar o dobro"; grau de cada passo indicado).**
- **A conta (medido aqui):** ~56 FPS são 17,7 ms por quadro. Sem nenhuma espera (C-1 e C-3 perfeitos) o quadro vira o
  trabalho da trás, 27,3 ms: **36,6 FPS de teto** com este trabalho. Para o dobro, a trás precisa fazer ~10 ms a menos
  por quadro (−35%), com a frente abaixo disso. As esperas e o diagnóstico (R1, ~3 ms estimados) não chegam lá sozinhos.
- **Custo por item, contra a referência (lido nas notas dela, `NX2_NOTES.md` linhas 135, 141, 145, e
  `NX2_GPU_THREAD_SPLIT.md`, tag `fritchii-v5.8.4`; números de 2026-10-29/30 no Mario Kart World, antes das otimizações
  posteriores):** preparo de draw de 5,8 a 6,4 µs; com o split, 59 a 63 mil draws por segundo com a trás 92% ocupada.
  Aqui: 5,65 µs e 56 mil por segundo com a trás 78% ocupada. **Por draw, os dois são do mesmo tamanho.**
- **Dedução (hipótese, só aritmética):** 1.980 draws por quadro a 56 FPS pedem ~111 mil draws por segundo, quase o
  dobro do maior número que as notas da referência mostram. Se ela roda esta vista a ~2× na mesma máquina, o mais
  provável é que **o jogo mande menos trabalho por quadro lá**: menos draws, menos pares de instância ou menos
  dispatches. O jogo decide quanto desenhar pelo que lê da emulação, e já há casos medidos aqui: o relógio de GPU muda
  a resolução dinâmica do Ocarina e tirou 30% dos draws do FE (`gpu-contract-inventory.md` 7.10.33). Candidatos nesta
  vista: o resultado das queries de oclusão (46 mil reports por segundo, um por draw; se respondermos "visível" onde a
  referência responde zero, o jogo desenha tudo), o tempo de GPU que o jogo lê (LOD, distância de desenho) e o
  resultado do culling por compute. A conclusão "a oclusão perde força" (seção 2, referência externa de 2026-11-11)
  vinha de comparar o crescimento ao andar, não o trabalho absoluto: **volta a ser candidata**.
- **O que decide (pedido ao usuário):** a referência na mesma vista, com o perfil dela ligado (`EDEN_NX2_GPU_PROFILE=1`
  na cópia do usuário de `nx2_switches.txt`, `%APPDATA%\fritchii\`; lido no código: a cada 10 s ela loga a parcela
  de cada zona da thread, os métodos por segundo com quantos repetem o valor, e os dispatches). `draw.end` (`0x585`)
  por segundo dividido pelo FPS dá os pares por quadro; as zonas dão os draws. Mesmo trabalho por quadro: a diferença é
  custo e as linhas C-1 a C-4 continuam. Trabalho menor: o próximo passo é achar qual resposta da emulação muda o que o
  jogo desenha, antes de qualquer otimização.

**O que derrubaria estas leituras:** C-00 mostrando a vista sem as estatísticas muito acima de 28 FPS (muda as
contas absolutas, não a ordem); D4 contando os pares; uma segunda partida na mesma vista com outro patamar ou outra repartição (é uma
partida e uma captura); `ready after releasing fences` diferente de zero em outro jogo nativo (Bananza, Pokopia: sem log
com essa linha em `docs/logs/`); o contador D4 mostrando que os pares sem draw não são `count` zero; C-0 sem mudança
(tira a hipótese do item 8, não as outras).

#### Noite de 2026-11-12: a referência na mesma cabana (C-R) e o perfil sem estatísticas (planejador, 2026-11-12; build `23e3908`)

Partidas em `docs/logs/2026-11-12-noite-23e3908/`. **Build:** todas são de `23e3908`, o executável compilado de manhã.
O `dev` não compilava no MSVC desde `88a65d5` (B4, passo 2; `C4062` nos `switch` sobre o estágio, corrigido em
`0edacc7`), então o build da tarde falhou e o executável antigo continuou instalado. Por isso **nada de B2b, B3, B5, D4 e
D5 rodou**. Os perfis `nophi`, `nobarrier` e `noshader` deram `unknown policy` no log (erro, não silêncio) e rodaram o
padrão: as cinco partidas do Ocarina têm a mesma configuração, e só uma é guardada.

- **Ocarina `171710`, `base`, parado na saída da cabana** (janela de 49 a 69 s, medido, uma partida): **31,5 FPS,
  quadro de 31,8 ms**, 1.624 draws por quadro. A trás fica ocupada 24,3 ms por quadro (76%), a frente espera a trás
  18,8 ms por quadro, e o `other busy` é 29%. Cauda de 45 a 75,5 s: 70 quadros por minuto acima de 40 ms, 4 acima de
  50 ms, nenhum acima de 100 ms; `1% low` de 21,3 FPS (9 quadros). Não é saldo contra `084755` (28,3 FPS, ~1.980 draws
  por quadro): a câmera não estava no mesmo lugar.
- **A referência, Fritchii v5.8.4 (`oot-gather-fix-4f5c53149b`), na cabana, mesma máquina** (anexos da pasta; medido,
  uma partida por braço; o lugar da câmera é o do usuário, não o mesmo quadro). Com `EDEN_NX2_GPU_PROFILE=1`: 41,4 e 42,4
  FPS nas duas janelas de 10 s depois do aquecimento (`ReportWorstFrame`: 414 e 424 quadros, 2 e 0 acima de 33 ms) e
  ~74 mil draws/s na trás, **~1.750 draws por quadro**. Sem o perfil, com `EDEN_NX2_NO_MESH=1`: 44,6 a 44,9 FPS. Nas
  duas partidas, o log mostra o patch embutido "Dynamic FPS by Dark (built-in)" aplicado: é o add-on que o usuário tinha
  desligado nas comparações anteriores. Ele muda o passo da lógica do jogo, não os draws (hipótese).
- **C-R respondido (A1): a diferença é custo, não trabalho.** A referência faz o mesmo trabalho por quadro, ou um pouco
  mais (~1.750 contra 1.624 draws), a 42 a 45 FPS. A trás dela gasta ~905 a 928 ms de CPU por segundo, 154 ms deles em
  espera do split, para ~74 mil draws/s. São ~10,4 µs por draw sem a espera, contra os nossos 15,0 µs (`busy` ÷ draws/s).
  A comparação é hipótese: os dois contam a trás com instrumentos diferentes. **Consequência:** C-1 a C-4 (M.2, grupo C)
  são o caminho para os 40 FPS. Na cabana, 40 FPS pedem ~6,8 ms a menos por quadro (de 31,8 para 25 ms).
- **M0 do B4 sem resposta.** O log do Fritchii não tem linha que confirme a `EDEN_NX2_NO_MESH`, e não vieram capturas.
  Os ~3 FPS a mais da segunda partida misturam o custo do perfil com o do mesh.
- **Perfil de CPU sem estatísticas (A2), partida `171936`, perfil `play`, parado na saída da cabana** (13,9 s, 91.691
  amostras, PDB casado; medido, uma captura). A repartição da trás é **a mesma** do perfil `084755`, que tinha as
  estatísticas ligadas: cada função difere em até ~1 ponto. Em `171936`, contra `084755`:
  - laço da trás: 15,6% de tempo próprio, contra 17,2%;
  - `Execute`: 5,4% de tempo próprio, contra 4,4%;
  - draw: 36,6% inclusivo, contra 37,2%;
  - `ConfigureImpl` com storage: 17,8%, contra 17,2%;
  - `ConfigureImpl` de vértice e fragmento: 8,0%, contra 9,1%;
  - `KeplerCompute::CallMethod`: 16,9%, contra 16,3%; dentro dele, `DispatchNativeCompute` dá 7,2% e
    `AccelerateInlineToMemory` 7,9%;
  - `ProcessMethodCall`: 8,7%; dentro dele, `CounterReport` dá 3,2%;
  - `ProcessDirtyRegisters`: 2,7%.
  As estatísticas não deformam onde a trás gasta, então a seção 9.1 e o ranking de M.2.1 continuam valendo.
  `AccelerateInlineToMemory` (8% da trás) é quem chama o `IsRegionGpuModified` do CQ4. Falta medir quanto dele é o
  próprio envio.
- **O que derrubaria:** uma partida da referência no mesmo quadro com outra contagem de draws; os ~10 µs por draw da
  referência sendo artefato da instrumentação dela (só um perfil de CPU dela diria; `diagsession_json.py --process`).

#### Porta da cabana em `0edacc7`: o B2b e o B3 ligados, e D4 e D5 (planejador, 2026-11-12, noite)

Partidas em `docs/logs/2026-11-12-porta-0edacc7/` (medido, uma partida por braço). **Parado na porta da cabana:**
- `180606`, `base`: **27,75 FPS, quadro de 36,0 ms**, 1.724 draws por quadro, trás a 16,62 µs por draw;
- `180931`, `noshader`: 30,85 FPS, 32,4 ms, 1.747 draws, 14,33 µs.
- Girando no próprio eixo (`180438`, `base`): 27,4 FPS, p95 de 57 ms.

A referência faz **45 FPS na mesma porta** (captura do usuário, `anexo-porta-fritchii-v5.8.4.jpg`; o número é o do
contador dela, não do nosso método). **Para 40 FPS faltam ~11 ms por quadro.** Deles:
- ~3,6 ms são as duas mitigações de shader. A decisão sobre elas está em `native-shader-gaps.md` S15.47 e depende do
  B4;
- o resto é da cadeia frente/trás. D4 e D5 (`ocarina-walk-design.md` 37) mudam o grupo C de M.2: C-2 passa a mirar os
  ~11 mil pares por quadro que só acumulam instância, e C-1 fica limitado às esperas quietas (~28%).
O B4 vai desenhar mais (a porta, objetos), e isso custa: o saldo se mede na rodada do B4.

### Bananza e Pokopia

Nenhuma medida por este método. Antes de qualquer item que custe no caminho deles, uma partida de âncora.

**Primeiras partidas por este método (`23e3908`, 2026-11-12, `docs/logs/2026-11-12-noite-23e3908/`; medido, uma partida
cada; não são âncora, porque o build é velho):**
- **Bananza `172143`**, `base`, `Conservative`, parado na caverna onde o save carrega (janela de 62 a 82 s): **32,3 FPS**,
  7.488 draws por quadro, a trás em 86,5% e 3,57 µs por draw, e a frente esperando a trás 19,8 ms por quadro: o limite é
  a trás. Cauda de 62 a 90,5 s: 9 quadros por minuto acima de 40 ms, 2,1 acima de 100 ms; `1% low` de 18,0 (9 quadros).
  Na captura (`anexo-bananza-caverna-23e3908.jpg`), o chão em volta da plataforma sai preto: provavelmente o defeito
  conhecido (hipótese).
- **Pokopia `172427`**, `base`: abre e roda **a 60 FPS travado** (janela de 76 a 96 s: 59,8 FPS, 2.666 draws por quadro,
  a trás em 48%, a frente esperando o jogo 8,6 ms por quadro). Folga de sobra.

### Partidas de comparação pedidas ao usuário (2026-11-10)

Para separar "o emulador é o limite" de "esta cena é pesada": o usuário vai rodar o **FE num lugar tranquilo** e o
**Pokopia** (leve, limitado a 60 FPS), perfil `base`, ~30 s parado em cada. O que se tira delas:

- **FE tranquilo contra a praça:** se o tempo da trás por draw e a espera de lock por aquisição forem os mesmos, o custo
  da praça é quantidade de trabalho (draws por quadro), não um caminho ruim específico dela.
- **Pokopia:** com o FPS limitado, o que vale são as razões (trás por draw, ocupação, espera pelo jogo) e quanto sobra de
  folga em cada thread. É também a primeira âncora do Pokopia.
- Em cada uma, anotar o **uso da GPU** no gerenciador de tarefas (o log não mede a GPU).

## 3. As métricas são confiáveis? (auditoria de 2026-11-10; sete partidas do FE e duas do Ocarina)

**O que se confirmou (medido):**

- **Contadores independentes batem.** No FE, o tempo em que a thread de trás não está ocupada, por quadro, é igual ao tempo
  em que a frente espera o jogo mandar trabalho (9,5 e 9,5 ms no `dev`; 8,6 e 8,7 ms na âncora; 35,9 e 35,9 ms com as
  janelas em `0`). No Ocarina, o span `query prepare` e o cronômetro `PrepareCounter` dão o mesmo número (41,8% e 41,7%).
- **O FPS do CSV bate com as linhas `[FrameStats]`** nas janelas estacionárias (diferença abaixo de 1%).
- **A cena do FE é reproduzível:** 3.764 a 3.776 draws por quadro em seis partidas de dois builds (±0,2%).
- **Ruído entre partidas (duas por braço):** FPS ±0,5%; tempo da trás por draw ±0,5%.

**O que estava errado no método, não nos contadores:**

1. **A métrica principal é cega fora da thread de trás.** `AGENTS.md` 7 punha "tempo da trás por draw" em primeiro. Com as
   janelas em `0` o FE cai de 19,3 para 12,6 FPS e essa métrica **não se mexe** (11,43 contra 11,38 µs): a perda inteira
   está na espera pelo jogo (35,9 contra 9,5 ms por quadro), que o log já imprimia e o método não lia. Na comparação com a
   âncora ela mostrou +2,8% quando o quadro piorou 4,1%: 1,2 ms na trás e 0,9 ms fora dela.
   **Correção em `gpu-contract-inventory.md` 7.9.34:** o `dev` está a −4,0% da âncora, não a −2,8%.
2. **"Ruído de 0,3% a 0,5%" não vale por relatório.** Dentro de uma partida os cinco relatórios variam 3 a 4%, sempre com
   a mesma forma (a cena tem um ciclo de ~20 s). Vale a média dos cinco, ou a comparação relatório a relatório na mesma
   posição; nunca um relatório solto.
3. **Janela que não é estacionária passava sem aviso.** Na partida com as janelas em `0` o custo por draw sobe 26% do
   primeiro ao quinto relatório. A ferramenta agora marca isso.
4. **`1% low` e `p99` das janelas de 5 s (hoje do tamanho da opção de Debug, padrão 4 s) não servem para decidir:** com ~100 quadros por janela, são um quadro só. Na
   janela inteira de 20 s (~390 quadros) a mediana e o p95 servem.
5. **A meta do usuário é medida com as estatísticas ligadas.** Elas custam até ~0,5 FPS no FE saudável e mais num build
   doente (`gpu-contract-inventory.md` 7.9.8, F8). Perto do limite da meta, vale uma partida no perfil `play`.

**O que os números de hoje dizem sobre os gargalos (medido; a interpretação é hipótese onde indicado):**

- **FE na praça:** de um quadro de 51,5 ms, a thread de trás é o limite em 42 ms (82%) e o jogo em 9,5 ms. As threads do
  jogo somam ~44 ms por quadro **esperando os locks dos caches** em `OnCPUWrite` (~135 mil aquisições por segundo, ~6,5 µs
  cada), na âncora e no `dev`. Hipótese: parte dos 9,5 ms "do jogo" é o jogo parado nesse lock. Só a repartição por
  thread (P2) ou um perfil (P6) dizem.
- **Ocarina andando:** a thread de trás é o limite em 95% do quadro. Os dois maiores custos são os segmentos de oclusão
  (61 ms por quadro) e o `other busy` (50 ms por quadro), que **não tem repartição nenhuma**. Atacar só o primeiro deixa
  o segundo como novo teto.
- **GPU:** nada no log mede o tempo da GPU. O worker do Vulkan fica 20% ocupado nos dois jogos. **Relato do usuário
  (2026-11-10): o uso da GPU fica em ~70%, em todos os builds que ele olhou.** Não está saturada, mas não está ociosa: um
  ganho grande na CPU pode esbarrar nela. Grau: observação do usuário, sem número por cena; falta medir por jogo (P6).

**6. O CSV estava desalinhado do log (achado do codador no relato 27 de `ocarina-walk-design.md`; corrigido pelo
planejador em 2026-11-12).** O `perf_report` punha o `t_ms = 0` do CSV no horário da linha `[FrameStats] ligado` (o
`Begin` da sessão), mas o zero do CSV é o **primeiro present**. Entre os dois ficam o menu e as telas de carga (de 0 a 8 s
nas partidas guardadas), então a ferramenta contava os quadros de outro trecho. Hoje a âncora é o horário de cada linha de
janela fechada menos a soma das durações (mediana das janelas), e a conferência foi trocada. Antes ela comparava a média de
FPS das janelas com a do trecho e só acusava trecho que não fosse estável. Agora são duas conferências exatas: (a) janela
por janela, em tempo do CSV, a contagem de intervalos e o maior intervalo batem com a linha (o CSV é desta partida);
(b) cada linha cai a até 0,25 s de âncora + durações (a âncora está certa). Mutações, nas 13 partidas guardadas com janela:
âncora deslocada ±0,3 s ou +2 s derrubam 13 de 13; âncora no `Begin` derruba 12 de 13 (na que sobra os dois horários
ficam a menos de 0,25 s); o CSV de outra partida é acusado; sem mutação, 0 falhas (eram 3). **Efeito nos números já
publicados (grau: medido, ferramenta antiga contra nova, mesmas partidas):**

| Partida | Antes | Agora |
| --- | --- | --- |
| FE `091337` (âncora `c95aa82`) | 20,15 FPS, 3.765 draws/quadro | 20,49 FPS, 3.703 |
| FE `091218` (`8dc7044`) | 19,32 FPS, 3.773 | 19,60 FPS, 3.719 |
| FE `053719` (`f2c2daf`) | 19,64 FPS, `SELF-CHECK` falhava | 21,12 FPS |
| FE `215807` (`2258780`, `nativetime`) | 18,97 FPS, 162 quadros | 19,89 FPS, 238 quadros |
| Ocarina `063707` (`d89f3c5`) | 29,71 FPS, 483 quadros | 30,24 FPS, 604 quadros |
| Ocarina `064330` (`d89f3c5`) | 26,17 FPS, `SELF-CHECK` falhava | 28,17 FPS |

Comparações entre dois braços com a mesma demora até o primeiro present continuam valendo. A âncora contra o `dev` de
2026-11-10, por exemplo, sai −4,3% em FPS em vez de −4,0%, dentro do ruído de ±0,5% por braço. **Número absoluto citado
antes de 2026-11-12 e tirado de partida com menu ou carga longa:** refaça a conta com `perf_report.py` antes de usá-lo
como âncora ou como meta. A tabela da seção 2 não foi reescrita: os números dela ficam como registro do método antigo, e a
próxima rodada do saldo já usa o novo.


**7. Parecer do diff do perf_report sobre `8208a0d` (revisor, 2026-11-12).**

**Veredito: bloqueado. [B] aberto: Perf-B1.** Peça `1036299`, contra item 6 e pedido da caixa.
A correção do Begin para o primeiro present é coerente com `frame_stats.h`, WindowAccumulator/CsvText, e com
`Recorder::OnPresent`: a primeira amostra abre a janela, e o intervalo que a fecha pertence a ela (verificado por leitura).
Excluir o parcial de End é correto. O bloqueante está na conferência nova, não nessa escolha de origem.

- **[B] Perf-B1 — snap sem limite pode certificar o CSV de outra sequência (verificado por sonda).**
  `perf_report.py`, analyse/snap ajusta cada limite ao timestamp mais próximo, sem limitar o deslocamento nem exigir
  a duração que a linha declara. A checagem (b) usa o hi **não ajustado**, derivado da soma das próprias linhas do log;
  ela não verifica a distância do timestamp escolhido no CSV. Assim, o desvio que (a) apagou não chega a (b).
  **Contraexemplo novo, sem alterar a ferramenta nem dados reais:** log com primeiro present em 1 s, oito linhas
  fechadas a cada 4 s, cada qual declarando 80 intervalos e max 600 ms; oito reports de trás a 5,9,…,33 s.
  CSV com linha inicial `0,` e timestamps calculados pela soma dos frametimes: em cada par de lotes de 80 intervalos,
  o primeiro soma 3.750 ms, o segundo 4.250 ms. Cada lote tem um intervalo de 600 ms no começo e 79 intervalos iguais
  de `(total-600)/79` ms. É um CSV internamente consistente. Sua primeira janela real de pelo menos 4 s termina
  em **4,350 s, com 81 intervalos**, não em 4,000 s com 80. snap(4) escolhe **3,750 s** e a contagem artificial volta
  a 80. O mesmo acontece nas fronteiras ímpares seguintes; max continua 600 ms. analyse(--from 4 --to 33) retorna
  **True**, sem SELF-CHECK FAILED, e imprime números por quadro, embora o CSV contradiga as janelas do log.
  **Fecha quando:** conferir também as fronteiras/durações reais no CSV com erro limitado ao arredondamento acumulado
  justificável, sem absorver um desvio de 250 ms como se fosse arredondamento de 1 ms. O contraexemplo deve falhar,
  um par log/CSV compatível deve passar, e retirar a proteção deve derrubar o teste por asserção. As 13 partidas
  relatadas devem continuar passando ou ter divergência explicada; não se exige outro jogo/rodada Windows.
- **[D] Perf-D3 — “âncora certa” é mais forte que a evidência.** A origem é estimada pelas próprias linhas;
  a mediana/tolerância de 0,25 s mede consistência temporal entre elas, não uma referência independente ao present.
  A tolerância é explícita e não é sozinha [B]; não deve servir de tolerância ao snap dos timestamps do CSV.
  Alternativa: chamar a checagem de consistência e declarar erro/precisão esperados; os textos “exatas” e “proves
  the CSV belongs to the log” não são garantias de identidade. A compatibilidade dos números não substitui os metadados.
- **Fora do diff:** não reabri Perf-D1/D2 do lote mecânico nem o método de escolher a janela de reports.

**Rodou:** sonda sintética acima sobre analyse real, com assert de que o CSV errado foi aceito; leitura da emissão
FrameStats/CSV e diff check. **Não rodou:** nenhuma repetição das 13 partidas e mutações relatadas no item 6 e
validation-log; sem refazer o saldo ou as medidas publicadas, sem jogo/MSVC/GPU. O contraexemplo mostra uma falha
na conferência, não prova que as novas medidas das partidas reais estejam erradas.

**8. Delta de Perf-B1 e decisão sobre Perf-D3 (planejador, 2026-11-12; sobre `e629322`).** **Perf-B1:** a conferência
não aproxima mais nada. `check_csv` reproduz, a partir do CSV, as janelas pela regra do próprio gravador
(`frame_stats.h`, `WindowAccumulator`: a janela fecha no primeiro present com `t - abertura >= janela`). Cada janela
reproduzida tem de ser a linha do log, uma a uma: mesma contagem, mesma duração até o arredondamento de 1 ms da impressão
(0,6 ms de tolerância, sem acúmulo, porque cada duração vem do `t_ms` do CSV, que tem 1 µs) e mesmo maior intervalo
(0,05 ms). Isso vale para **todas** as janelas fechadas da sessão, não só as do trecho. A origem também passa a ser exata:
horário da linha menos o fim reproduzido da janela (mediana). O ajuste ao quadro mais próximo saiu. Teste novo,
`tools/perf-report/test_perf_report.py` (6 casos): um par compatível passa e acha o primeiro present; o contraexemplo do
item 7 falha (a primeira janela do CSV fecha em 4,350 s com 81 intervalos); uma janela que termina 5 ms depois, com
contagem e máximo iguais, falha; um máximo diferente, com contagem e fim iguais, falha; uma linha 0,5 s fora do relógio
falha; e o `analyse` inteiro recusa o contraexemplo com `--from 4 --to 33`. Mutações (cópia do script, sem cache de
bytecode): sem a conferência de identidade, só a contagem, tolerância de duração de 0,3 s, sem o máximo, sem a
consistência, origem no `Begin`: cada uma derruba casos por asserção; o controle sem mutação passa. Nas 13 partidas
guardadas com janela, todas as janelas de cada sessão batem com o CSV e nenhuma falha; os números por quadro ficam os do
item 6, a menos de 1 quadro (o `063707` dá 605 quadros e 30,23 FPS). **Perf-D3: incorporada.** A conferência de 0,25 s
agora se chama consistência entre o relógio do log e os presents, e não aparece mais como prova da âncora. A prova de que
o CSV é da partida é a identidade janela a janela, que é mais forte que antes, mas continua sendo comparação de
números, não metadados (o commit no cabeçalho do CSV não é conferido contra o log; fica como está).


**9. Parecer do delta de Perf-B1 sobre `a64d908` (revisor, 2026-11-12).**

**Veredito: aprovado. Perf-B1 fechado; [B] abertos no delta: nenhum.** Peça `66be623`, contra item 7, relato no item 8.

**Verificado por leitura:** read_csv_text mantém a primeira amostra sem intervalo e converte os timestamps para us;
replay_windows abre no primeiro present e fecha no primeiro `t-open >= window_us`, como WindowAccumulator. Não há snap.
check_csv compara cada janela fechada do log com a janela reproduzida, inclusive fora do trecho de análise: contagem,
duração até 0,6 ms e máximo até 0,051 ms. A duração vem dos extremos reais, sem somar arredondamentos das linhas.
O contraexemplo antigo fecha em outro timestamp/contagem e agora é recusado. A origem usa o fechamento reproduzido;
a tolerância de 0,25 s ficou separada como consistência dos relógios (Perf-D3 incorporada), sem absorver erro de fronteira.
Um erro devolve csv_ok falso, e analyse não usa os timestamps para publicar métricas por quadro. Os testes incluem o
contraexemplo fim a fim, deslocamento só da duração, máximo diferente, consistência e origem correta no par compatível.

A comparação continua sendo compatibilidade numérica, não prova de identidade por metadados, como o item 8 declara.
Não reabri o fallback explícito para sessão sem janela fechada, a escolha da janela de reports nem Perf-D1/D2.
**[D] novo:** nenhum. **Fora do delta:** nada.

**Rodou:** só leitura do delta, testes e fonte do gravador; diff check limpo. **Não rodou:** não repetidos seis casos,
seis mutações por asserção com controle verde e as 13 partidas relatados no item 8/validation-log; sem novo jogo,
MSVC, GPU ou recálculo do saldo. O encerrado é o conserto da ferramenta; números históricos seguem a ressalva do item 6.

## 4. O que falta medir para localizar gargalos

Em ordem de valor por custo. Diagnóstico continua desligado por padrão (`AGENTS.md` 4).

- **P6, sem código, pedido ao usuário (uma vez por jogo):** uma captura do perfil de CPU (o mesmo perfilador de F8) no FE
  na praça e no Ocarina andando, com o perfil `play`; e o uso da GPU no gerenciador de tarefas nessas duas cenas. Responde
  de uma vez "o que é o `other busy`" e "qual thread do jogo é o limite", e diz se P2 e P3 valem o código.
- **P8, o que custa dentro de `FillImageViews` (primeiro da fila desde 2026-11-11):** no Ocarina o span `resolve` vai de 2%
  a 57% do tempo da thread de trás conforme a câmera gira, e é o que limita o quadro depois do passo 3 da oclusão
  (`gpu-contract-inventory.md` 7.5.52). Contadores sob `BackStats::Enabled()`, numa linha nova do relatório: views
  consultadas e as que erraram o cache; imagens criadas e apagadas; uploads (quantos, bytes, tempo) separados em primeira
  vez e reenvio de imagem já existente; tempo de conversão ou decodificação por formato; tempo em resolução de
  sobreposição. Com isso se decide entre upload fora da thread, cache e pré-carga, e se algum item de 6 serve.
  **Observação do usuário (2026-11-11):** o FPS cai girando pelo mesmo eixo pela décima vez, então não é textura nova. O
  código tem três caminhos que refazem trabalho numa view já conhecida (verificado por leitura, `texture_cache.h`):
  `VisitImageView` com `table.Read` devolvendo `is_new` (a entrada da tabela de TIC foi reescrita); `RefreshContents`
  reenviando a imagem inteira porque uma escrita do jogo na mesma página a marcou `CpuModified` (`WriteMemory`); e
  `SynchronizeAliases`. Os contadores têm de separar os três, e o reenvio tem de dizer **quantas imagens distintas** e
  quantas vezes a mesma no intervalo, com os bytes: reenvio repetido da mesma imagem é o sinal de marcação falsa por página.
  **As métricas, em ordem de valor (planejador, 2026-11-11; substituem a lista genérica acima onde divergem):**
  1. **Bytes reenviados idênticos.** Em `RefreshContents`, com as estatísticas ligadas, guardar por imagem o hash dos bytes
     do jogo no último envio e comparar no envio seguinte: reenvios, bytes reenviados e, deles, **quantos eram iguais ao
     envio anterior**. É a medida direta de trabalho jogado fora: perto de 100% diz marcação falsa; perto de 0% diz que
     o jogo reescreve mesmo a textura. Interferência a declarar: um hash por envio, só no caminho que já lê esses bytes.
  2. **Tempo do `resolve` por caminho**, com carimbo só nos caminhos que fazem trabalho (entrada de tabela nova,
     criação de imagem, envio, aliases); o caminho de acerto não ganha carimbo e sai por diferença do span.
  3. **A pior chamada do intervalo:** duração da `FillImageViews` mais longa e o que ela fez (imagens criadas, envios,
     bytes). Liga as travadas de 0,8 a 1,4 s do CSV a uma causa.
  4. **Imagens distintas reenviadas e a campeã:** quantas imagens distintas, e a mais reenviada (endereço, tamanho,
     formato, vezes).
  5. **Quem marcou:** das escritas que marcam uma imagem `CpuModified` (`WriteMemory`), quantas cobrem menos de 1% dos
     bytes da imagem. Escrita minúscula que invalida imagem grande é o padrão da marcação por página.
  6. **Entradas de tabela "novas"** (`DescriptorTable::Read` com descritor diferente do guardado) por segundo, separadas
     da primeira leitura.
  7. **Imagens apagadas por caminho (acrescentada em 2026-11-11, `gpu-contract-inventory.md` 7.10.2):** coletor de lixo
     (normal, prioridade alta, agressivo), `UnmapMemory`, sobreposição resolvida e sobreposição ignorada de
     `JoinImages`, outros; e, no relatório, a memória usada, `expected_memory` e `critical_memory` em MiB.
  8. **De onde vêm as imagens criadas:** quantas voltam a um endereço de imagem apagada nos últimos segundos com a mesma
     descrição (recriação) e quantas com outro tamanho (redimensionamento); o resto é imagem nova de fato.
  13. **O tempo de envio por etapa (acrescentada em 2026-11-11, `gpu-contract-inventory.md` 7.10.22):** dentro do
     caminho "upload", separar leitura da memória do jogo (com o flush que ela provoca), desentrelaçamento, conversão de
     formato, gravação do comando e o hash do próprio diagnóstico; por formato das três imagens mais caras do
     intervalo. E, para a imagem mais reenviada, por qual caminho ela foi criada (alvo de render por clear, alvo por
     draw, textura amostrada, blit, DMA).
- **P1, relatório por quadro:** o relatório de 4 s ganha os quadros apresentados no intervalo e imprime, por quadro, o que
  a ferramenta calcula por fora (tempo de quadro, draws, trás ocupada, espera pelo jogo, espera da frente, espera de lock).
  Só formatação de contadores que já existem mais a contagem de `OnPresent`.
- **P3, repartir o `other busy`:** tempo dos métodos fora de draws por classe (escrita de registrador, execução de macro,
  `TickWork`, sincronizações), sob `BackStats::Enabled()`.
- **P2, espera por thread:** além da soma, a thread que mais esperou os locks dos caches no intervalo e quanto.
- **P4, modo só de quadros:** CSV e `[FrameStats]` sem os carimbos dos spans, para medir o FPS que o jogador vê e o custo
  das próprias estatísticas em cada build.
- **P5:** o contador que dá ~2^64; número impossível tira a confiança do relatório inteiro (`AGENTS.md` 5.1).

## 5. Rodada de otimização (decisão do usuário, 2026-11-10)

"Vamos fazer o Zelda rodar mais ou menos antes, e aí fazemos uma rodada de otimização." Até lá:

- **Entra agora só o que faz o Ocarina rodar:** as recusas da cena 3D (S13, barreira `0x942`, ISBERD;
  `ocarina-plan.md` O0.20) e o custo dos segmentos de oclusão (`gpu-contract-inventory.md` 7.5.26), porque a ~7 FPS o jogo
  não está rodando. **Confirmado pelo usuário (2026-11-10): "rodar mais ou menos é ser jogável, mesmo que tenha algum
  probleminha aqui ou ali".** O critério de saída desta fase é o Ocarina jogável na cena 3D; defeito pequeno de imagem
  não segura a rodada de otimização.
- **Fica para a rodada:** P1 a P5, o `other busy`, a espera de lock do FE, os dois `vkQueueSubmit` por fence, e qualquer
  ganho no FE. O saldo do FE (seção 2) continua valendo como teto enquanto isso.
- **Prioridade dita pelo usuário (2026-11-10): shaders.** "É a maior reclamação da comunidade: imagina ficar 5 minutos pra
  carregar 15 mil e ainda ficar travando enquanto constrói mais." Na rodada, a carga e o engasgo de shader vêm antes de
  ganho de FPS médio. **Não temos nenhum número nosso disso:** quantos pipelines o Ocarina e o FE criam, quanto leva cada
  um (tradução, SPIR-V, driver), quanto do cache em disco é reaproveitado entre partidas e entre builds, e quantos são
  refeitos quando a tradução muda (o S13, o S13b e o S13c mudam). Medir isso é o primeiro item (P7), antes de escolher
  entre o que os forks fazem (seção 6, itens 19 e 20) e outra saída.
- **A rodada começa pelas medidas** (as partidas de comparação acima e P6), não por mudança de código.

### Insumos externos para a rodada: notas de versão do Fritchii v5.7 (usuário, 2026-11-10)

Grau de tudo abaixo: **nota de versão colada pelo usuário, não lida no código**. Serve de lista do que procurar nos forks
(`AGENTS.md` 4) quando a rodada começar ou quando um sintoma nosso bater com a descrição. Tag `fritchii-v5.7`, `52317bf`.

| O que a nota diz | Onde olhar | O que tem a ver conosco |
| --- | --- | --- |
| a thread de GPU do emulador deixa de parar à espera da placa quando o jogo lê de volta algo que a GPU produziu (~5 FPS em luta) | `zortos293/Lichii` #1028 | as nossas esperas na thread de trás: drenos de oclusão (7.5-D2), `Finish`, `semaphore readbacks` |
| geometria esticada e **áreas brancas** depois de mudar de área: o jogo libera memória de GPU e reusa o endereço, e o emulador continuava mostrando a memória antiga | #1199 e seguintes | defeito de mapeamento que podemos ter igual; candidato se aparecer branco ou geometria errada só depois de trocar de área |
| cache de texturas limitado também pelo que o Windows pode entregar, não só pela VRAM; limpeza a partir de ~7,5 GB | #1210 | memória do processo (hoje 15 GB no Ocarina, por outra causa: `native-shader-gaps.md` S13.23); conferir o nosso limite depois do S13c |
| o Ocarina roda em 6 núcleos emulados e cada um recompilava o mesmo código depois de uma carga; núcleos ociosos passam a compilar antes | (sem PR citado) | engasgo depois de carga; JIT, fora da GPU |
| leitura de arquivos do jogo deixava de ser limitada a 40 MB/s; limpeza de memória em segundo plano espera a carga | (sem PR citado) | tempo de carga; conferir se temos o mesmo limite |
| dois objetos pulados no cemitério de Kakariko | #279, #1186, #1181 | recusas de programa; comparar com as nossas quando chegarmos lá |
| "Preparing shaders" uma vez depois de mudar a tradução | — | a compilação em segundo plano com progresso que não temos |

**Fritchii v5.8 (`6e11fee`, nota colada pelo usuário em 2026-11-11; mesmo grau: não lido no código):**

| O que a nota diz | Onde olhar | O que tem a ver conosco |
| --- | --- | --- |
| "Preparing shaders" só roda de novo quando uma versão **muda a tradução**, não a cada atualização | (sem PR citado) | P7: a chave do cache tem de depender da tradução, não do build; nós mudamos a tradução três vezes num dia |
| uploads e downloads de textura mais rápidos, menos engasgo ao carregar áreas | `zortos293/Lichii` #784 | candidato do tipo "função pura" (descompressão e cópia); o nosso perfil mostra ~6% em `ASTC::DecompressBlock` |
| o código do jogo compila mais rápido depois de cargas: uma checagem de depuração do emulador de CPU, feita a cada bloco, é pulada | (sem PR citado) | JIT; conferir se herdamos a mesma checagem |
| a pasta de dados passa a ser própria e os caches não são copiados, então a preparação roda uma vez | — | nada a portar; lembra que cache de shader perdido é custo de usuário |

## 6. Otimizações do Fritchii e do Lichii candidatas a porte (levantamento de 2026-11-10)

Levantado por um agente de pesquisa, só leitura. **Grau: mensagem completa e `--stat` de cada commit; nenhum corpo de diff
foi aberto.** Mecanismo, funções e números são o que o commit diz. Lido: `Frizti/Fritchii`, branch `nx2` (`f66ea63`) e a tag
`fritchii-v5.7` (`52317bf`, branch `oot-gather-fix`, 960 commits além do `nx2`); o `zortos293/lichii` só pelos portes. Os
números são do Ocarina numa RTX 4080. Nenhum dos símbolos citados existe no nosso `src` (busca por nome; mecanismo
equivalente com outro nome não foi comparado: o nosso split pode já cobrir os itens 9 e 16). Antes de portar qualquer um,
ler o diff (`AGENTS.md` 4).

| # | Commit | Mecanismo | Ganho citado | Porte | Bate com o quê nosso |
| --- | --- | --- | --- | --- | --- |
| 1 | `f00e2692` (padrão em `5b970411`) | read-back assíncrono (núcleo do Lichii #1028): a thread da GPU só grava e submete as cópias; a thread do jogo espera o tick e escreve os bytes | 51,9 → 56,9 FPS em luta | grande, contrato | as esperas da trás por fence (7.5-D2, `Finish`) |
| 2 | `3965ffbd`, `5944a098`, `ed74cb00` | reports e fences sem alocação por report (functor de 40 B, ids em FIFO, listas que mantêm a capacidade) | 45 → 50 em Castle Town, somado ao 3 | pequeno a médio | um report por draw no Ocarina (7.5.26) |
| 3 | `c338269b` (padrão em `0d9dc6e3`) | `FlushCommands` não submete quando nada foi gravado desde o último flush | submits vazios 4.600 → 145 por segundo; 43,0 → 45,6 FPS | **pequeno** (+17 linhas) | **o nosso item aberto dos dois `vkQueueSubmit` por fence**; medimos 4.840 submits/s no Ocarina |
| 4 | `e976a8b6` | a leitura de DMA de macro espera só os próprios reports, não todos os fences | 8 a 15% da trás ao andar; desligado por padrão lá | médio | os nossos 9 mil drenos/s de `macro memory` no Ocarina (7.5.26) |
| 5 | `0d8c7444` | o puller pula o dreno de `FenceRelease` quando a trás não achou nada a liberar | ~2.350 drenos/s, ~280 ms/s da frente | médio | drenos da frente |
| 6 | `561f87ab` e seguintes | handle de textura de storage buffer vira programa avaliado por draw | sem número | grande | **S13c, já em implementação, do nosso jeito** |
| 7 | `25892ea1` | sequência de uploads em ordem vira um comando com um par de barreiras | 55,9 → 57,8 FPS; desligado por padrão | médio | reordenação de uploads (T4.2) |
| 8 | `a34e72fe`, `e423d1bd`, `c737012e` | leituras e escritas do jogo em páginas nunca escritas pela GPU respondidas sem os mutexes dos caches | núcleos do jogo gastavam 16% nos mutexes | médio, contrato | **a espera de lock do FE: ~44 ms por quadro em `OnCPUWrite`** (seção 3) |
| 9 | `9b8b6fdd` | escrita de registrador com o mesmo valor descartada cedo na frente | macro da frente 250 → 236 ms/s | pequeno | o `other busy` (P3) |
| 10 | `9e8cb73e` e seguintes | páginas do banco de uniforms nativo comparadas só quando podem ter mudado | ~2,3 GB/s de `memcmp` evitados | médio | bindings nativos (7.9) |
| 11 | `19c35831` | memo de binding de constant e storage buffer enquanto nada muda | sem número | médio | span `buffers` |
| 12 | `bc83af56` | `GetDeviceMemoryUsage` reusado por 50 ms; `TickWork` testa um atômico antes do mutex | sem número | pequeno | — |
| 13 | `0add1e56`, `41962232` | ticks do master semaphore em linhas de cache próprias; reset do banco de queries no worker | ~100 µs por banco na AMD, nada na NVIDIA | pequeno | — |
| 14 | `f93124a6` (padrão em `6129793a`) | sem upload para depth target que é limpo em seguida; uma espera de GPU por quadro no coletor | 41,3 → 43,8 FPS | pequeno | — |
| 15 | `8921f9ba` (padrão em `f549632a`) | render target substituído por outro de forma diferente morre em 60 quadros, sem download | VRAM 7,8–10,5 → 5,2–5,7 GB; 42,2 → 46,9 FPS | médio | memória |
| 16 | `9479d8fa`, `e3d8e9c6` | a frente deixa de drenar a trás a cada entrada de command list | Bananza: 114 a 139 mil esperas/s | médio a grande | o nosso split; conferir se já temos |
| 17 | `4f68b8a0`, `07b38b3c`, `1735a6fd` | pool de `VkImage` e realocação de render target | ~+3 FPS cada; ~2,4 GB de VRAM | grande | — |
| 18 | `7d75f913` | staging de upload mantido; sem upload para imagem que uma cópia sobrescreve inteira | uploads seguravam o draw 2 a 68 ms | médio | — |
| 19 | `a3baf8e3`, `a5de5055` | tradução de shader fora da thread da GPU para draws que podem ser pulados | sem número | grande | carga e engasgo |
| 20 | `223819b3` e seguintes | pré-compilação de pipelines por receita e a tela "Preparing shaders" | ~0,7 s → 40–70 ms por shader novo | grande (~3.000 linhas) | carga |
| 21 | `b0d0ff43`, `7147facb` | núcleos emulados ociosos compilam o que outro já compilou, 20 ms a cada 100 ms | recargas 1,64 → 1,34 s; sem o limite o boot piorou | médio | JIT |
| 22 | `e1c7514d`, `28a71116` | desliga o ritmo de 40 MB/s na leitura de arquivos | dormia 36 a 151 ms em cargas | **pequeno** (+9) | conferir se herdamos |
| 23 | `c43b2932` (teto em `5b970411`) | coletor de texturas limitado pelo commit do sistema; teto de 7.680 MiB | VRAM 10 → ~6 GB | pequeno | memória |
| 24 | `5e8db75a` | timer de alta resolução na thread de timing (Windows) | relato de um jogador, 30–40 → 50 FPS | pequeno | — |
| 25 | `45e164c1` e seguintes (Lichii #1199) | desmapeia todas as faixas de GPU da memória que o jogo destrói (correção) | sem número | pequeno a médio | áreas brancas ao mudar de área |

**Avisos do levantamento:** o porte deles do #1028 é parcial; três padrões foram ligados e revertidos no mesmo dia sem
motivo no commit (EXP24, EXP26, EXP28); o #72 (liberar fences com downloads) foi revertido; **EXP24 e EXP25 localizam um
ponto no módulo `main` do Ocarina por build: são específicos do jogo e não entram aqui** (`AGENTS.md` 4).

**Leitura do planejador, para a rodada de otimização (seção 5), depois do S13c:**

1. **Item 3 primeiro:** +17 linhas, é o nosso item aberto dos submits vazios, e o nosso número (4.840 submits/s no
   Ocarina) é igual ao deles de antes (4.600). Caminho curto de `AGENTS.md` 2.
2. **Item 22:** +9 linhas; só conferir se temos o mesmo limite de leitura.
3. **Itens 2, 4 e 5:** atacam o mesmo lugar do nosso 7.5-D2 (reports e drenos por draw). Ler antes de mexer de novo lá.
4. **Item 8:** é a única pista externa para a espera de lock do FE, que é o maior custo não atacado do nosso jogo de
   referência. Contrato; pede desenho.
5. **Item 1:** o maior ganho citado e o maior porte. Só com os anteriores medidos.
6. **Itens 19 e 20:** resolvem a carga, com a troca que o usuário observou (a cutscene inicial deles trava mais que a
   nossa nos primeiros 30 s: pagam a compilação com o jogo rodando).

### 6.1 Segundo levantamento (2026-11-11): o que entrou nos forks depois, ou faltava na tabela

Feito por um subagente (regra de `AGENTS.md` 2), só leitura. **Grau: mensagem completa e `--stat` de cada commit; corpo do
diff aberto só em `d20c3270`, `1c8474ee` e `05899fd3`. O planejador não conferiu nenhum.** Lido: Fritchii, todos os 28
commits de `52317bf` até a tag `fritchii-v5.8.4` (`4f5c5314`, 2026-11-11, ponta de `oot-gather-fix`); `zortos293/lichii`
`nx2` (`babdb6b`, desde 2026-11-01; os outros 419 branches não); `Eglantine-Community/Eglantine` `nx2` (`6be10b5`) e as
pontas de 19 branches `fix/*` e `perf/*`. `Frizti/Lichii` é o mesmo repositório que o Fritchii e `Djihads80/eglantine` é
espelho do Eglantine. "Padrão" é o que a mensagem diz, não o código. Antes de portar, ler o diff na ponta.

| Assunto nosso | Commit (onde) | Mecanismo, pela mensagem | Número citado | Padrão lá |
| --- | --- | --- | --- | --- |
| 7.10, envio em alvo novo | `27226d2` (zortos #141) | pula o envio do alvo de render novo que um clear sobrescreve inteiro (alvos de cor) | ~4 alvos por quadro; envios ~15% da trás; Kokiri 46,5 contra 40,2–42,5 FPS | — |
| 7.10, envio em alvo novo | `05899fd3` (Fritchii; zortos #818) | páginas de imagem escrita pela GPU e descartada ficam marcadas "velhas"; imagem nova toda em páginas velhas nasce sem envio | Castle Town: ~400 alvos novos/s, ~9 GB enviados por 30 s | ligado, depois desligado por `34a36273`; estado atual não conferido |
| 7.10, imagem substituída | `39b54e91` (Fritchii v5.8.x) | o item 15 passa a matar também a substituída que a CPU leu uma vez | 150–170 mil "mantidas" por janela, ~6.000 imagens, 11,1 GB | desligado |
| 7.10, custo de apagar | `dbd9572` (Eglantine) | apagar imagem sem percorrer as tabelas de todos os canais | **362 µs → 3,7 µs por imagem apagada** | — |
| 7.10, memória | `446c34a` (Eglantine) | imagem apagada é liberada quando a GPU passa dela, não 8 quadros depois | placa de 8 GB, Mario Kart World: VRAM 6,75 → 6,34 GB; quadros acima de 100 ms 22 → 15 | — |
| 7.10, teto | `669751e2` (zortos #1129), `78f38e07` (#268) | teto do coletor proporcional ao orçamento em placas de 10 GiB ou mais; 5/8 do orçamento | Kokiri numa RX 6700 XT: 1% low 21,8 → 30,8; MKW numa RTX 5080: 53,0 → 58,7 FPS | ligado |
| 7.10, pool | `3c09b127`, `1b65dfe8` (Fritchii) | o pool do item 17 passa a aceitar alvos de alocação dedicada; teto de 1,5 GiB | pool de 512 MiB despejava 1.150–1.400 imagens por 600 quadros | parcial |
| resolução dinâmica | `2940d9fab` (zortos #84), `01ee235c1` | timestamp de report em nanossegundos para título do Switch 2; `Boost`/`Overclock` dividem por 4/16 só o tempo desde o último present | "Ocarina of Time sizes its dynamic resolution from GPU marker durations within a frame"; 854x480 → 1920x1080 com o divisor 4 | ligado (Fritchii desde a v5.7); **não temos** (`gpu-contract-inventory.md` 7.10.31) |
| custo de envio | `db3fdb29` (zortos #784) | swizzle e unswizzle block-linear em unidades de 16 B | 15,8 → 21,8 GB/s (RGBA8 1024²) | ligado |
| custo de envio, ASTC | `e4a2b2e` (Eglantine), `6d4c595`, `d590d51` (zortos #296) | redecodifica só as camadas escritas de arrays ASTC grandes; reaproveita as imagens de decodificação; varredura mais barata | MKW: envios 15–16 GB → 0,2–0,5 GB por 600 quadros; VRAM 6,34 → 5,90 GB | — |
| drenos `macro memory` | `1c8474ee` (Fritchii, EXP53) | a trás avalia a macro de renderização condicional; a frente deixa de drenar na leitura de DMA dela | a maior espera da frente lá: 116–246 ms/s; ganho não medido | desligado |
| drenos `macro memory` | `274ce2d1` | **reverte** o estreitamento dos drenos de DMA de macro (o nosso item 4): sem ganho, ~20 mil dispatches/s entre a leitura e a escrita | — | revertido |
| espera da trás | `3165a2b` (zortos #103) | escrita da CPU em página escrita pela GPU vira upload, não download | "o Ocarina escreve estruturas pequenas ao lado de dado de GPU ~230 vezes/s, o que deixava a trás esperando 60% do tempo" | — |
| listas de comando | `3099486` (zortos #752), `266cb620`, `6baafdd7` | canal suspenso enquanto a cópia de uma lista escrita pela GPU não termina; a lista espera só as palavras que a GPU escreveu | ~2.400 esperas/s, um quarto do tempo em Kokiri | parte ligada |
| locks dos caches (FE) | `e0c4c8e9` (item 8 ligado por padrão) | escritas do jogo em páginas nunca escritas pela GPU sem os mutexes | Castle Town: giro em lock 11,6% → 7,6%; 43,0 → 45,3 FPS | ligado |
| locks dos caches (FE) | `e74510aa`, revertido em `4f5c5314` | bits por página para leituras do jogo sem mutex | **piorou: 56,0 → 53,4 FPS**; os bits custam mesmo desligados | revertido |
| páginas quentes | `d20c3270` (EXP48; Eglantine `f27522b`) | páginas que a CPU reescreve todo quadro deixam de ser protegidas | Kokiri, A/B intercalado: quadro 25,9 → 24,7 ms; chamadas de proteção −71% | desligado; mexe no gerenciador de memória suja (W1 e P0) |
| custo por draw | `c7e807d` (zortos #858), `079941f` (#412) | pula a sincronização de aliases quando nenhum mudou; pipeline procurado uma vez por draw | Bananza: ~7% da trás, 17,5 → 18,7 FPS; ~2,5% e ~3% da trás | — |
| shaders (P7) | `0ab7736` (zortos #1036) | cache de shaders v2 como cache de pipelines: log com checksum, fila de compilação priorizada, binários do driver por `VK_KHR_pipeline_binary` | — | — |
| shaders (P7) | `3fa6ab5d` e seguintes; `d2294dbf`, `4ec4b3b9`; `d03cd4cd`; `f253d02a` | pipelines ligados de bibliotecas por estágio (ligado na NVIDIA); caminho rápido de pipelines pré-compilados; carimbo da preparação por hash dos arquivos do tradutor; reconstrução de pipeline de compute sem segurar o dispatch | dispatch esperava até 2,8 s | ligados |
| correção geral | `506a5ca5`, `f84b9056`; `c0fa5c09` | faixa de dispositivo velha do Switch 2 liberada (áreas brancas ao trocar de área); pipeline despejado mantém os slots de ponteiro de storage | — | ligados |

### 6.2 As notas do Fritchii (2026-11-11): o que elas dizem e o que não dizem

Lidas por um subagente na tag `fritchii-v5.8.4` (`4f5c5314`): `NX2_NOTES.md` inteiro, `NX2_GPU_THREAD_SPLIT.md`, `AGENTS.md`,
`tools/nx2-precompile/README.md` e ~20 arquivos de `docs/`. **Grau: relato do subagente sobre o texto das notas; nada
conferido pelo planejador.** As notas são em boa parte herdadas do Lichii e do Eglantine e medem quase tudo no Mario Kart
World.

- **O que não está lá (confirma a observação do usuário):** nenhuma nota sobre a série `EXP` recente (alvo substituído,
  varredura fria, pool de imagens, páginas quentes, respostas sem lock, "Preparing shaders"), nem sobre resolução
  dinâmica ou envio pulado em alvo limpo. O desenho do que eles fizeram nesta semana não está no repositório.
- **Vale para o 7.10, a conferir no nosso código antes da rodada do passo 2:**
  - "~38% da memória de vídeo era espaço vazio em blocos de 256 MiB" do alocador; o uso vinha do driver, então **apagar
    imagens não baixava o número** e o coletor não parava. Correção deles: blocos de 64 MiB e "uso menos a folga dos
    blocos" (`7b0ff0b`). O nosso coletor também usa o uso do driver (`TickFrame`, `GetDeviceMemoryUsage`): se a folga
    for grande aqui, o passo 2 libera imagens e o coletor continua apertando.
  - Um alvo recriado a cada uso porque a GPU o endereçava numa faixa não mapeada e cada consulta ganhava um endereço de
    CPU novo (~5.400 imagens por 600 quadros); correção: endereço substituto fixo por endereço de GPU.
  - O coletor de buffers comparava o uso do dispositivo inteiro com limites de buffer e despejava até 64 buffers por
    quadro; correção: orçamento próprio dos buffers.
  - Tentativa **sem efeito**: idade mínima de 120 quadros no coletor ("no difference over three runs").
- **Shaders (P7):** o cache de shaders do driver da NVIDIA, no tamanho padrão, guardou ~33 mil de 132 mil pipelines e
  **descartou o resto em silêncio**; com "Unlimited" ocupa ~2,6 GB. O Ocarina tem ~133 mil pipelines. Estados de compute
  com ponteiro nulo reconstruídos depois custam ~4 s cada. Draw nativo nunca é descartável para compilação assíncrona.
- **Divisão da thread da GPU:** o desenho deles é o mesmo em linhas gerais (a frente interpreta listas e macros, só a
  trás toca o rasterizador). Lista de atalhos **rejeitados com contraexemplo**: drenar só páginas historicamente escritas
  pela GPU, espiar a memória antes de um acquire, satisfazer acquire com release enfileirado, pular pipeline não
  construído. Tirar os downloads de buffer nos fences quebrou a saída de compute lida pelo jogo; voltaram com
  armadilhas de leitura, sem reteste completo.
- **Fire Emblem:** o substituto deles para o DLSS do jogo é ligado **pelo título e por uma impressão digital do programa
  de saída**, bilinear com remoção de jitter; a nota diz "sem alegação de ganho de FPS". Nós não ligamos nada por jogo.
- **Ocarina:** a névoa lavada vem do fog volumétrico lendo sondas "104–122 MiB além de um ponteiro" (um teto de 64 MiB
  dava zeros); a causa raiz está aberta lá. A macro de renderização condicional lê dois contadores de query por DMA.
- **Método:** três rodadas A/B alternadas; avisos contra usar contador de CPU como prova de FPS e contra ruído de
  processo externo (um laço de `nvidia-smi` custou um núcleo por 12 h).

## 7. Ideias do `Goldoire/fefw-recomp` (levantamento de 2026-11-11, pedido do usuário)

Recompilação estática do FE para Windows, com runtime próprio em Vulkan; não é emulador. Lido em `38fbde1` por um agente de
pesquisa, só leitura. **Grau: relato do agente sobre código e comentários; o planejador conferiu por busca só quatro pontos**
(o alvo de 30 FPS em `runtime/games/fefw/fefw_play.cpp`, o comentário "GPU addresses ARE host addresses" em
`runtime/src/gfx/nvn/nvn_core.h`, o comando `EvaluateDlss` em `nvn_cmd.h`, o tamanho de sombra em `fefw_res.cpp`). Licença
GPLv3, como a nossa base: porte de trecho cita origem e SHA (`AGENTS.md` 4). Antes de portar, ler o código.

**O que eles são e por que não se compara direto.** O runtime assume no nível da **API NVN**: o jogo chama `nvnCommandBuffer*`,
o runtime grava registros tipados e uma thread os reproduz em Vulkan. Não existe pushbuffer, método nem macro, que é onde está
~75% do tempo da nossa thread de trás no FE (`macro writes`, seção 2). O caminho deles até 60 FPS não é o nosso.

**Fatos sobre o FE que valem para nós, qualquer que seja a técnica:**
- **O jogo mira 30 FPS no console** (o alvo é gravado em `main` 0x7bf1c0; o passo da lógica é `60/alvo`). Os nossos ~19,5 FPS
  na praça são contra um teto de 30, não de 60. Os modos de 60 e 120 deles são um patch desse valor mais correções de relógio.
- **O jogo renderiza na metade da saída por lado** (saída 2560x1440 no dock) e chama o DLSS do console
  (`nvnCommandBufferEvaluateDlss`) com jitter, vetores de movimento e profundidade próprios. Há seis configurações de render,
  com o tamanho do mapa de sombras; cinco mapas de sombra.
- Estrutura do quadro, dos comentários: SSAO que desintercala a profundidade e escreve arrays 2D a partir de draws sem
  attachment; 118 shaders de compute; compute de iluminação que **indexa além do tamanho do UBO** (eles ligam robustez por
  isso); composição de bloom que amostra o próprio attachment; UI por cima de um alvo RGBA8 sRGB. O jogo **religa programa,
  buffers, texturas e objetos de estado antes de quase todo draw** (comentário de `same_binds`).

**Ideias, na ordem em que eu as olharia (planejador):**

| # | Ideia (onde está lá) | O que atacaria aqui | O que falta saber |
| --- | --- | --- | --- |
| 1 | **Traduzir todos os shaders do jogo antes de jogar**: os shaders estão no `romfs` em BNSH (`tools/shaders/ampere/extract_corpus.py`; formato da seção de controle em `tools/shaders/docs/AMPERE.md`); o setup extrai e traduz tudo, e em execução só carrega por hash | P7 (carga e engasgo de shader, a maior reclamação): hoje só traduzimos o que o jogo liga | o nosso tradutor depende de estado do draw (especialização); quanto do corpus dá para traduzir sem ele |
| 2 | **Arquivo de chaves de pipeline em ordem de primeiro uso + partes de GPL compiladas quando o programa é ligado** (`nvn_prewarm.cpp`, `nvn_gpl.cpp`): pipeline desconhecido é ligado das partes na hora e trocado pelo completo depois | P7: engasgo ao encontrar pipeline novo; os minutos de carga | o que o nosso cache em disco já faz; se usamos `VK_EXT_graphics_pipeline_library` |
| 3 | **Ligar a memória do jogo direto como buffer** (`VK_EXT_external_memory_host`, `nvn_gpu_pool.cpp`), com espelho na placa para páginas lidas e páginas "quentes" (reescritas todo quadro) deixadas na memória do host; armar proteção de página com orçamento de tempo | uploads de UBO por draw e o rastreio de escrita: `buffers` e `stage buffers` (~12% da trás no FE) e a espera das threads do jogo pelos locks dos caches (~44 ms por quadro) | é mudança de contrato do cache de buffers; coerência entre o que o draw gravou e o que a GPU lê depois; o 7.9 já faz algo parecido para storage |
| 4 | **Não refazer binding igual ao anterior e cache de descritores por conteúdo** (`same_binds`, `SetCache`, memos conferidos por `rt_check`) | `handles`, `push images`, `desc compare`, `resolve` (~23% da trás no FE) | quanto do nosso custo é religar o mesmo; os nossos bancos reaproveitados já cobrem parte |
| 5 | **Um `vkQueueSubmit` por quadro** (`submit_batch=frame`) | fazemos 700 a 850 submits/s no FE (~36 por quadro) e 849/s no Ocarina | por que submetemos tanto (fences, acquires); o custo de cada submit no Windows |
| 6 | **Transcodificar ASTC para BC7 com cache em disco por hash do conteúdo**, em thread, com substituto provisório (`tools/textures`, `nvn_texprep.h`) | custo de recriar textura (7.10) e carga; hoje recomprimimos para BC3 a cada criação | tamanho do cache em disco; qualidade |
| 7 | **Orçamento de memória por detalhe**: abaixo de 9 GiB de VRAM, descartar o mip de topo das ASTC grandes (`texture_detail=half`) | o requisito de 8 GB (`gpu-contract-inventory.md` 7.10.4) | é opção do jogador (4.1, encruzilhada 3) |
| 8 | **`EvaluateDlss` como gancho do upscaler**: entradas, saída, jitter e vetores de movimento exatos | qualidade e escala de resolução no FE | como o nosso código trata essa chamada hoje |
| 9 | **Ferramentas**: tempo por fase do draw em µs (`replay_stats`), PNG dos alvos depois de um draw escolhido (`trace_snap`), esconder draws por hash de shader ao vivo (`skip_fs_file`), partidas roteirizadas (`prof_run.py --press A@34 --shots`) | investigação de defeito visual (`AGENTS.md` 8) e o comando `bench` que ficou combinado | — |
| 10 | Passe sem barreira no fim quando só escreveu os attachments; resultados de compute mantidos na placa com a página protegida para leitura da CPU | custo de barreiras; downloads de storage | medir se pesa aqui |

Fora do alcance de um emulador de comandos: a tradução do código do jogo, a thread que só grava registros NVN, o patch de 60 e
120 FPS como recurso do runtime (para nós seria um cheat do jogo, depois de a praça chegar a 30).


## 8. API Vulkan, estruturas de dados e número de chamadas (planejador, 2026-11-12; pedido do usuário; sobre `4899646`)

Três perguntas do usuário, em sequência: (a) há chamadas Vulkan 1.1 ou 1.2 no caminho quente que valha trocar por versões
ou novidades do 1.3? (b) há ineficiência de algoritmo ou de estrutura de dados, ou lugar para um "hack" (assembly,
constante mágica)? (c) dá para melhorar a arquitetura geral cortando chamadas? Fontes: leitura do código em `4899646` e a
partida `084755` com o perfil de CPU dela (`docs/logs/2026-11-12-saida-cabana-23e3908/`; uma partida, uma captura, com as
estatísticas ligadas; a captura caiu provavelmente no trecho lento de 86,5 a 101,2 s, seção 2). Nada rodou no Windows.
Percentuais "da trás" são da thread `GPUBack` no perfil.

### 8.1 API Vulkan: trocar 1.1/1.2 por 1.3 não rende (verificado no código)

- **Já em uso:** timeline semaphore (1.2) nas fences e no submit (`vk_master_semaphore.cpp`, `MasterSemaphore::Wait` e
  `SubmitQueueTimeline`); estado dinâmico estendido 1 e 2, núcleo do 1.3, ligados por padrão (`dyna_state = EDS2` em
  `common/settings.h`; `RasterizerVulkan::UpdateDynamicStates`); `vkCmdBindVertexBuffers2`
  (`BufferCacheRuntime::BindVertexBuffers`); sincronização 2 pelo wrapper (`vulkan_wrapper.h`,
  `CommandBuffer::PipelineBarrier`, tradução 1:1 das máscaras); descritores além do 1.3 (`VK_EXT_descriptor_buffer`, push
  descriptors e update templates em `GraphicsPipeline::ConfigureImpl`).
- **Não usados, e por que não rendem agora:** *dynamic rendering* no lugar de render pass e framebuffer: a CPU por draw não
  muda (`Scheduler::RequestRenderpass` já sai cedo comparando três campos); ganharia só na primeira vez de cada combinação
  de alvos; muda a chave dos pipelines e invalida o cache em disco (contrato). *Máscaras finas do sync2* (as barreiras de
  `BufferCacheRuntime::PreCopyBarrier`/`PostCopyBarrier` são "tudo → transfer → tudo"): aliviam a GPU, que não é o limite
  (~70% de uso, usuário), e existem também no sync1. *`pipeline_creation_cache_control`* (`FAIL_ON_PIPELINE_COMPILE_REQUIRED`):
  mexe nas travadas (P7), não na média; com shaders síncronos (padrão, `use_asynchronous_shaders = false`) o ganho é pequeno.
- **Candidato fora do 1.3, sem código:** o EDS3 está **desligado por padrão** (`dyna_state = EDS2`). Na NVIDIA ele torna
  dinâmicos blend, color write, logic op e outros, o que reduz as variantes de pipeline: menos compilação ao andar, efeito
  nas travadas, não na média. Medida que decide, numa rodada que já for acontecer: Ocarina andando na cabana, EDS3 contra
  EDS2 (opção do emulador), pipelines criados e quadros acima de 40 ms por minuto. Risco conhecido: os desvios para AMD em
  `UpdateDynamicStates`. `VK_EXT_graphics_pipeline_library` é a ferramenta de verdade contra o engasgo de shader: item
  grande, fora desta seção.
- Coerente com o alvo do caminho de mesh pedido pelo usuário (1.3 mais `VK_EXT_mesh_shader`, `native-shader-gaps.md` S15.37).

### 8.2 Assembly e constante mágica: não pagam aqui

O MSVC x64 não aceita assembly inline, e os intrínsecos que importam já são usados (`__rdtsc`, `Pause`). O custo da cadeia
é acesso à memória (árvores, tabelas de página, mutex) e volume (8.5), não aritmética. As constantes que existem são ajuste
de comportamento, não truque: o spin de 8.192 `Pause` em `GpuSplit::BackLoopImpl`, a devolução do anel a cada 4.096
palavras, os 32 trechos de `MemoryManager::contiguous_runs`, `DRAWS_TO_DISPATCH`. No `CPUCore_0`, `GetCNTPCT` com
`GetClockTicks` (~11%) e as leituras pelo caminho lento (`Read32` → `HandleRasterizerDownload`, `IsCommittedPage`, ~8%) têm
cara de espera ativa do jogo (hipótese, item 1 da seção 2): acelerá-las só faz o jogo girar mais vezes, e a frente nunca
espera o jogo.

### 8.3 Correção: o "laço do anel" do perfil é quase todo espera da trás (verificado no log e no código)

Os itens 5 e 7 de "Parado na saída da cabana" (seção 2) contaram o tempo próprio de `BackLoopImpl` e `Execute` (21,6% da
trás; `BackLoopImpl` sozinho tem 17,5%) como custo do volume do anel. **Não é.** (a) No log da partida, a linha
`Split handoffs` diz `back idle 76576 times/s (2.9 us each), slept 0% of them` aos 83,8 s, e o mesmo "0%" aos 87,8, 91,8 e
95,8 s: a trás **nunca dorme**; toda a ociosidade dela (20,6% a 22,5% do tempo) é o spin de até 8.192 `Pause`, que mora
no corpo de `BackLoopImpl` (episódios de ~3 µs, bem abaixo do fim do spin). (b) Com as estatísticas ligadas, o mesmo corpo
lê `__rdtsc` a cada entrada (R1). O trabalho próprio do laço é o `Execute` (4,4%) e pouco mais. **Continua valendo:** o
`other busy` é volume (60 a 80 ns por entrada, conta das estatísticas, não do perfil) e os pares vazios (item 6). **Muda:**
o que um "anel mais barato por entrada" pode render é bem menor que os 21,6% sugeriam; "menos entradas" (8.5) continua.
Observação, sem medida: nos ~21% ociosos a trás ocupa um núcleo lógico inteiro girando, ao lado das seis threads do jogo e
da frente (16 lógicos, 8 físicos).

### 8.4 Estruturas no caminho quente da trás (perfil `084755`; código verificado em `4899646`)

| # | Ponto | Perfil (% da trás) | O que é | Ideia | Classe; destino |
| --- | --- | --- | --- | --- | --- |
| E1 | `MemoryManager::DeviceContiguousSize` | 2,5 próprio, mais `GpuToCpuAddress`; inclusive via `NativeStorageBinding` 2,2 e `ComputeStorageBufferBinding` 2,3 | trava um `std::mutex` a cada binding de storage nativo, varre 32 trechos em linha e, na falta, anda a tabela página por página até 2× o pedido (`WalkContiguousRun`); qualquer mudança de mapeamento invalida todos os trechos; o único chamador é `BufferCache::NativeStorageBinding` | saltar pelo `big_page_continuous`, que o `MemoryManager` já mantém; cache do último acerto; o mutex só se outra thread chamar (conferir a thread dona) | localizada no contrato 7.9 (`gpu-contract-inventory.md`; no FE já tinha 2,3%, 7.9.34); P-5 |
| E2 | `MemoryManager::FlushCaching` por draw | 4,0 no draw, 2,0 na renderização condicional | o acumulador vira `RasterizerVulkan::InnerInvalidation` nos quatro caches, com dois locks, a cada draw que acha algo pendente | primeiro um contador: sequências e bytes por flush; depois decidir se agrupar compensa | contrato (coerência); P-5 |
| E3 | `BufferCache::IsRegionGpuModified` | 2,5 próprio (inline upload, invalidação) | `RangeSet::Intersects`, busca em árvore a cada consulta | bitmap por página como filtro negativo; a árvore só com o bit ligado | localizada; P-5 |
| E4 | chave do pipeline | `CurrentGraphicsPipeline` 2,6 inclusive (`RefreshStages` 1,0) | `FixedPipelineState::Refresh` relê o estado fixo e `Next` compara a chave **em todo draw**, sem dirty (`PipelineCache::CurrentGraphicsPipeline`); os shaders já são protegidos por `Dirty::Shaders` | recalcular só quando um registrador da chave muda | localizada, com risco de imagem (flag de dirty faltando dá pipeline errado): teste que compare as duas chaves; P-5 |
| E5 | `BufferCache::FindBuffer` | parte de `UpdateGraphicsBuffers` (1,4 a 1,6) | lê `Settings::IsGPUFenceBehaviorAccurate()` a cada chamada; storage e texture buffers são resolvidos em todo draw (uniform e vertex pulam quando nada mudou) | a configuração lida uma vez por draw (mecânica); dirty para storage com cuidado (o binding nativo muda por outros caminhos) | mecânica e localizada; P-5 |
| E6 | `GraphicsPipeline::ConfigureImpl` | pequeno | `any_of` nos estágios procurando a saída VPRS a cada draw; o resultado é fixo por pipeline | calcular na criação do pipeline | mecânica; P-5 |
| E7 | `TextureCache::VisitImageView` | ~0,5 | `LeastRecentlyUsedCache::Touch` e `SynchronizeAliases` em todo acesso | já listado em P-5 (zortos `c7e807d`); mover na LRU uma vez por quadro | localizada; P-5 |

Juntos: **~4% a 8% da trás, 1 a 2 ms por quadro, como teto (hipótese).** Ajudam a chegar aos 30 FPS da vista, mas não
substituem C-1 (5,6 ms) nem C-2 (3,5 a 4,4 ms).

### 8.5 A cadeia é quase serial: o que isso diz sobre cortar chamadas (medido na seção 2; consequências deduzidas)

Pela conta da seção 2, o quadro de 35,4 ms é frente própria 8,8 + trás ocupada 27,3 + espera de fence 5,6 − sobreposição
6,3: as duas threads trabalham juntas só 6,3 ms por quadro, e ~1.000 drenos por quadro (900 de `macro memory`, 108 de
`semaphore acquire`) mais a espera de fence serializam o resto. Consequências:
- **Mover trabalho de uma thread para a outra não rende** enquanto for assim: cada microssegundo, em qualquer uma das duas,
  entra no quadro.
- **A opção B (terceira thread) piora no Ocarina hoje:** cada dreno teria de esvaziar mais um estágio
  (`future-optimizations-plan.md` 10.8).
- **Rende:** menos trabalho (menos entradas no anel, menos `draw.end` vazios, menos custo fixo por draw) e menos pontos de
  serialização (C-1, C-3).

Volume por quadro na vista (medido, seção 2): ~160 mil entradas no anel (4,5 milhões por segundo); ~128 mil escritas de
macro aplicadas na trás (~64 por draw); ~13,9 mil `draw.end`, dos quais 1.980 viram draw; 5,65 µs fixos por draw.

| Corte | O que some | Tamanho (hipótese) | Destino |
| --- | --- | --- | --- |
| Pares `draw.begin`/`draw.end` vazios resolvidos na frente | ~12 mil pares por quadro, cada um com pelo menos três entradas, uma macro na frente e um `ProcessDraw` que retorna cedo | 3,5 a 4,4 ms na trás e parte da frente | C-2, com o D4 |
| Escritas de macro em bloco (novo) | hoje cada escrita de macro é uma entrada `Direct` que a trás passa por `CallMethod` virtual, sombra, dirty e o `switch` de `ProcessMethodCall`, mesmo para registrador sem efeito; a escrita comum a registrador sem efeito já vai em lote pelo `method_sink` | parte dos 10,6 ms do `other busy`: talvez 1,5 a 3 ms depois do corte de cima, mais `Reserve`/`Commit` na frente | P-4, no mesmo desenho dos pares (`ocarina-walk-design.md` 5) |
| Chave do pipeline só com dirty; VPRS por pipeline | E4 e E6 | ~0,4 ms | P-5 |
| Menos drenos e esperas | espera de fence e acquires já satisfeitos que drenam (51%) | até 5,6 ms, mais parte dos 2,5 ms de paralelismo perdido | C-1, C-3 |

**Não fazer agora:** segurar os locks dos caches por vários draws (corta 2 a 4 lock/unlock por draw, que sem disputa custam
pouco, e alonga a espera das threads do jogo em `OnCPUWrite`, 8,6 ms por quadro andando, `ocarina-walk-design.md` 6);
juntar a gravação dos comandos Vulkan (o worker está em ~21% de um núcleo, fora do caminho crítico); B, C0 e C.

**Teto (conta, não previsão):** com os pares, as escritas em bloco e as esperas perto do estimado, a vista sai de 35 para
25 a 28 ms (36 a 40 FPS), perto do teto de 36,6 FPS da terceira leitura. Os cortes baixam o custo por unidade de trabalho e
valem nos dois desfechos de C-R; **a ordem não muda**: C-R e as rodadas sem código primeiro (`ocarina-walk-design.md` 30).

### 8.6 O que derrubaria estas leituras

O D4 mostrar que os pares são instâncias acumuladas e não retornos cedo (muda a forma do corte, não o tamanho); C-00 com a
vista sem estatísticas bem acima de 28 FPS (muda os números absolutos); um perfil novo, sem a captura no trecho lento, com
outra repartição; uma linha `Split handoffs` com `slept` acima de zero na ociosidade (muda 8.3).

## 9. Código desde 2026-11-10 revisto pelo desempenho (planejador, 2026-11-12; pedido do usuário; sobre `b3acd9f`)

**Método.** Os 117 commits de código com data de autoria desde 10/11, separados pelo que roda por draw, por leitura de
comando ou por escrita de registrador, e cruzados com o perfil de CPU da partida `084755` (Ocarina parado na saída da
cabana, build `23e3908`, `docs/logs/2026-11-12-saida-cabana-23e3908/`). Os percentuais são do tempo de **uma** thread no
perfil. Esse perfil tem interferência de ~20% no FPS (seção 2, "Parado na saída da cabana"), então os ms por quadro abaixo
são estimativa: percentual da thread × tempo de CPU dela no perfil ÷ quadros. Grau: leitura do código nesta sessão,
mais o perfil (uma partida).

| # | O quê (commit) | Onde pesa | Medido no perfil | O que muda |
| --- | --- | --- | --- | --- |
| **CQ1** | Alarme de faixa descartada em leitura de comando (`42b19bec`, `fecf89ae`; 7.10.18) | thread `GPU` (frente) em cada lista de comandos; thread do jogo em cada `SubmitGPFIFO`; trás em cada draw indireto | `ObserveGpuRead`: 0,83% da `GPU` e 0,69% de uma `CPUCore`, ~0,2 ms por quadro em cada | `std::atomic<std::shared_ptr>` **não é lock-free no MSVC**: cada leitura trava, copia o ponteiro (incremento atômico) e destrava, ao contrário do comentário ("uma carga atômica e um desvio"). E o conjunto de faixas só encolhe quando a memória é desmapeada, então no Ocarina ele fica não vazio o tempo todo, e toda leitura traduz página a página com busca binária. Proposta: um bit de páginas com bytes descartados (um bit por página do dispositivo, escrito sob o lock do cache), consultado sem trava. Só a página marcada faz a busca exata. A emissão do alarme e o contador ficam iguais (obrigação de 4.1 da mitigação `contained_images`) |
| **CQ2** | Alcance contíguo do binding nativo de storage (`8b57186a`, `31c1a792`; 7.9) | thread de trás, cada binding nativo de cada draw | `NativeStorageBinding` 4,28% da `GPUBack`; `DeviceContiguousSize` 2,0%, sendo 1,18% de tempo próprio; `GetMemoryLayoutSize` 0,64%; ~1 ms por quadro | O cache `contiguous_runs` tem **32** entradas com substituição circular e busca linear sob mutex. O Ocarina liga até 37 storage buffers num draw (o culling de folhagem, `shader_info.h`), então o cache provavelmente se descarta sozinho a cada draw (hipótese: o perfil mostra o percurso de páginas a cada chamada, não a taxa de acerto). Proposta: memória do resultado no próprio binding (endereço, pedido e `mapping_generation`), consultada antes de `GetMemoryLayoutSize` e de `DeviceContiguousSize`, com o cache de 32 como segundo nível; mais o contador de acertos e faltas na linha `Native storage bindings` |
| **CQ3** | Tabela de texturas em buffer por draw (`2e5549cc`, `8574c452`; S13c, S13.43) | thread de trás, cada draw com tabela em buffer de mais de um elemento | **não aparece** neste perfil: nesse build a cabana não traduzia as formas com tabela (S13d veio depois) | A cada draw: `GetSubmappedRange`, `DownloadMemory` em cada faixa, cópia de toda a extensão da tabela para `buffer_texture_bytes` e comparação byte a byte com a do draw anterior, só para saber se a decodificação pode ser reaproveitada. Proposta: reaproveitar pela geração de escrita da faixa (o rastreador de memória sabe se a CPU ou a GPU escreveram ali desde a última decodificação), sem ler nem comparar. **Primeiro a medida:** na rodada com as sombras (B2b, B3), os contadores `decoded`/`reused` que já existem e os bytes copiados por segundo |

**O que foi olhado e não é candidato:** D2 (`4900a706`: a busca extra no mapa de pipelines está no caminho lento, só
quando um pipeline novo é construído); D3 e D4 (`efd0c3a0`, `3c7a9d3b`: tudo atrás de `BackStats::Enabled()`, e o custo
das estatísticas já está declarado na seção 0). O resto do caminho quente da trás no mesmo perfil
(`BindHostGraphicsUniformBuffer` 2,4%, `SynchronizeAndMarkStorageBinding` 1,5%, `FillImageViews` 1,3%,
`PushImageDescriptors` 1,4%) vem de antes de 10/11 ou do desenho do 7.9 já medido em A/B (7.9.30, 7.9.34). Fica para P-5.

**Princípio dos redesenhos (usuário, 2026-11-12): passar o valor entre as camadas, não recalcular.** Quem já tem a
resposta a entrega com o dado: o binding guarda a chave e o resultado (CQ2), a submissão leva o "já conferido" com as
palavras e o cache de texturas publica um mapa de páginas (CQ1), e o rastreador de escrita diria se a tabela mudou (CQ3).
**Desenhos:** CQ2 em `gpu-contract-inventory.md` 7.9.35, CQ1 em 7.10.34 (classe contrato por causa das threads), os dois no
revisor. **Medida pura:** o usuário vai gravar um perfil com as estatísticas desligadas (perfil `play`) na saída da
cabana; ele dá o custo de CQ1 e CQ2 sem a interferência delas.

**Ordem sugerida:** CQ2 (maior, localizado no cache de trechos, com contador que confirma ou derruba a hipótese do
tamanho), CQ1 (pequeno, em duas threads que estão na cadeia do quadro), CQ3 depois da medida. Os três são **localizados**
(`AGENTS.md` 2): mudam como se chega a um resultado, não o resultado. Cada um tem teste de resultado igual e A/B contra a
âncora na mesma rodada.

### 9.1 O caminho quente inteiro: laços e buscas (planejador, 2026-11-12; pedido do usuário; mesmo perfil `084755` e o log da partida)

Tempo próprio por função nas threads que fazem o quadro (trás, frente, worker do Vulkan, jogo). Os números de chamadas vêm
da linha `Back thread tables and ranges` da mesma partida (relatórios de 103,8 a 111,8 s). Grau: medido numa partida, com a
interferência do perfil dita na seção 9.

| # | Onde | Medido | O que se faz hoje | Proposta (passar o valor, não recalcular) |
| --- | --- | --- | --- | --- |
| **CQ4** | `BufferCache::IsRegionGpuModified` (trás; chamado por `AccelerateInlineToMemory`, `InnerInvalidation` e `WriteMemory`) | 2,48% de tempo próprio da trás; **~830 mil consultas/s (~30 mil por quadro), 98,6% negativas, 100% dentro de uma página** | `lower_bound` num `boost::icl::interval_set` (árvore com saltos de ponteiro) a cada consulta | Um bit por página "pode ter faixa modificada pela GPU", mantido por quem escreve no conjunto, nos mesmos pontos, e consultado antes da árvore. Os 98,6% negativos viram um teste de bit, e só o positivo vai à árvore. **Mesma estrutura do CQ1b** (mapa de páginas na frente de um conjunto exato): uma classe só, dois consumidores |
| **CQ2b** | Ligação de uniform, de vértice e de índice (`BindGraphicsUniformBuffer`, `UpdateVertexBuffer`, `UpdateIndexBuffer`) | 27% das chamadas de `GpuToCpuAddress` da trás, que leva 2,97% de tempo próprio; o CQ2 cobre outros 42% | Traduz o endereço de cada buffer a cada draw | A mesma chave do CQ2 (endereço, tamanho, `mapping_generation`) guardada na posição de cada binding; CQ2 e CQ2b viram uma regra só do cache de buffers |
| **CQ3 (com a medida)** | Tabela de texturas em buffer (S13c) | 25,5 mil downloads de tabela/s; **0% de bytes iguais ao download anterior**; 7,4 mil reconstruções/s, todas de 1 elemento e 100% mudadas | Copia e compara os bytes para tentar reaproveitar a decodificação | Na cena medida o reaproveitamento por bytes **nunca acerta**: a comparação e a cópia guardada são custo puro. Proposta: para tabela de 1 elemento, decodificar direto, sem guardar nem comparar; o resto como no desenho de 9 (geração de escrita), quando houver tabela grande medida |
| **CQ5** | `Maxwell3D::FrontWrite` (frente), a cada escrita de método (~127 mil por quadro) | `IsInstanceLoopMethod` é 6,9% do `FrontWrite`, que tem 8,76% de tempo próprio da frente | Duas classificações por método, cada uma num `switch` fora de linha (`IsInstanceLoopMethod`, `FrontHandledOutsideDrawManager`) | Uma tabela de um byte de classe por método, montada uma vez, consultada com uma leitura. Ganho pequeno; mudança mecânica com teste de tabela igual ao `switch` |

**Olhado e não é candidato:** `ProcessDirtyRegisters` (o laço sobre as duas tabelas de dirty por escrita, enxuto, padrão do
yuzu); o corpo do `FrontWrite` (acesso direto a vetores; a escrita que repete o valor já é descartada ali);
`GpuSplit::Execute` (o despacho do anel); `GetCNTPCT` na thread do jogo (7,86%: é um `rdtsc` com multiplicação, e o custo é o
jogo consultando o relógio; hoje a frente nunca espera o jogo, então isso não limita o quadro); `GpuSplit::Drain` na frente
(56% de tempo próprio, mas já gira com `Pause()` e depois dorme). **Medida, não conserto:** o giro do `Drain` antes de
dormir (16.384 pausas, ~0,25 ms) é longo perto dos drenos medidos (10 a 106 µs), então a frente quase nunca dorme. Se ela
girar no mesmo núcleo físico da trás, rouba ciclos dela. O perfil sem estatísticas e uma partida com o giro menor dizem se
isso importa.

**Ordem sugerida, pelo ganho medido por esforço:** CQ4 (o mais claro: 30 mil consultas por quadro, quase todas negativas),
CQ2 com CQ2b, CQ1 (que reaproveita a estrutura do CQ4), CQ3 para tabela de 1 elemento, CQ5. Todos localizados, menos o CQ1 (threads).

### 9.2 Desenhos curtos de CQ3, CQ4 e CQ5 (planejador, 2026-11-13; para uma rodada de revisão antes do codador)

**CQ4, `IsRegionGpuModified` com mapa de páginas (localizada; dono: o cache de buffers, na thread dele).** Medido em 9.1:
~830 mil consultas/s, 98,6% negativas, todas numa página; 2,48% da thread de trás.
- **Arquitetura:** uma classe pura, `PageFilteredRangeSet` (cabeçalho em `common/` ou `video_core/`), que embrulha o
  `Common::RangeSet` com **a mesma interface** (`Add`, `Subtract`, `Clear`, `Intersects`) e mantém por dentro um bit por
  página de 4 KiB "alguma faixa toca esta página". O membro `gpu_modified_ranges` muda de tipo e os onze pontos que o
  alteram em `buffer_cache.h` ficam como estão. É a estrutura comum que CQ1 vai usar (7.10-D10): o mapa nasce aqui, e o
  CQ1 acrescenta a leitura sem trava quando o delta dele for aprovado.
- **Invariante:** bit ligado contém toda página tocada por alguma faixa. `Add` liga as páginas da faixa; `Subtract`
  recalcula cada página da faixa removida pelo conjunto (fica ligada se outra faixa ainda a toca); `Clear` zera.
  `Intersects` testa os bits das páginas da consulta e só vai à árvore se algum estiver ligado.
- **Memória e tamanho:** o mapa cobre o espaço de endereços de dispositivo, alocado na primeira faixa; o codador diz o
  tamanho na entrega, com teto de 1 MiB (acima, para e reporta).
- **Custo:** `Intersects` negativo vira um teste de bit; `Subtract` paga uma consulta à árvore por página da faixa
  removida (medir: as faixas removidas por download podem ser grandes). **Medida:** a linha que já conta as consultas
  ganha "respondidas pelo mapa"; perfil sem estatísticas antes e depois.
- **Testes:** resultado de `Intersects` igual ao do `RangeSet` puro numa sequência aleatória de `Add`/`Subtract`/`Clear`
  (oráculo diferencial); duas faixas na mesma página, tira uma, a outra continua achada. Mutações: não recalcular no
  `Subtract`; testar só a primeira página da consulta.

**CQ3, tabela de texturas em buffer de 1 elemento decodificada direto (localizada).** Medido: o reaproveitamento por
bytes nunca acerta na cabana (0%), e todas as reconstruções são de 1 elemento. Para tabela de 1 elemento, `buffer_handles`
não copia para `buffer_texture_bytes`, não compara com a cópia guardada e não guarda; decodifica o único registro. O
resto não muda. **Teste:** registro trocado entre dois draws dá o handle novo; mutação: guardar e comparar de novo.
**Medida:** contadores `decoded`/`reused` existentes e o perfil.

**CQ5, classe do método numa tabela (mecânica).** Uma tabela `constexpr` de um byte por método da frente (laço de
instância, tratado fora do gerenciador de draws, executável), montada a partir dos dois `switch` de hoje, que passam a
ser o oráculo do teste: para todo método, a tabela dá o mesmo que os `switch`. `FrontWrite` lê uma vez por escrita.
**Custo:** menos duas chamadas por escrita de método (~127 mil por quadro na cabana).

### 9.3 Parecer dos desenhos CQ3/CQ4/CQ5 sobre `e40bd75a` (revisor, 2026-11-13)

**Veredito:** CQ4 e CQ5 aprovados; CQ3 bloqueado por **Perf-B2**. Peça: 9.2. As peças são independentes;
o CQ4 não espera o delta de CQ3. Sem regressão medida que bloqueie os dois aprovados.

- **[B] Perf-B2 (CQ3): o teste proposto passa sem a otimização.** Evidência por leitura:
  `vk_graphics_pipeline.cpp`, lambda `buffer_handles`: no código atual, trocar o registro muda
  `cached->bytes == buffer_texture_bytes` para falso, decodifica de novo e já devolve o handle novo. Logo, guardar e
  comparar de novo (a mutação proposta em 9.2) mantém o resultado do único teste proposto. Viola `AGENTS.md` 5.3.
  **Fecha quando:** o desenho exige observação do trabalho eliminado para uma tabela de um elemento (por exemplo,
  contagem de cópias/comparações/guardas no caminho real extraído ou adaptado), além da correção do handle entre draws;
  a mutação que restaura esse trabalho derruba a asserção. Preservar também o caminho de tabelas maiores. Não basta
  afirmar ganho com `decoded`/`reused`: esses contadores medem decodificação, não as cópias/comparações evitadas.
- **[D] Perf-D4 (CQ4): a interface usada inclui `ForEachInRange`.** Os consumidores de `gpu_modified_ranges` em
  `DMACopy`, downloads e `ObtainBuffer` também a chamam; não são só os quatro métodos enumerados em 9.2.
  Alternativa: encaminhar as consultas/iterações da interface existente ao conjunto exato, mantendo o filtro encapsulado;
  testar a iteração após subtração/divisão e o espelhamento da cópia, além do diferencial de `Intersects`. A decisão de
  embrulhar o conjunto evita deixar os onze escritores para trás e cabe no contrato atual.
- **[D] Perf-D5 (CQ4): custo de `Subtract` depende da extensão, não dos intervalos presentes.** Sobre os 34 bits do
  dispositivo, pode fazer até 4.194.304 consultas à árvore para uma faixa do espaço inteiro, mesmo quase vazio.
  Alternativa: medir casos esparsos com faixas grandes, além do perfil do jogo, e considerar recalcular por palavras ou
  só páginas ligadas; o requisito é a mesma invariante, sem prescrever a implementação. O mapa denso ocupa 512 KiB,
  dentro do teto. CQ1 compartilha o mapa/invariante, preservando sua publicação e palavras atômicas próprias.
- **[D] Perf-D6 (CQ3): decodificação direta conserva sincronização e validação.** A cópia atual ocorre depois de obter a
  faixa e fazer download; eliminá-la não autoriza ler memória ainda suja na GPU nem pular `DecodeTableElements` (limites,
  exclusões e views nulas). Alternativa: separar o custo de guardar/comparar do custo da leitura coerente do registro.
- **CQ5:** conferidos `FrontWrite`, `FrontHandledOutsideDrawManager` e a classificação de instância. A guarda
  `method >= Regs::NUM_REGS` vem antes do acesso; a tabela substitui a classificação, mantendo shadow/replay e o
  tratamento executável. O teste exaustivo contra os switches congelados cobre a classificação proposta. Ganho continua
  estimativa até o perfil sem estatísticas, não promessa de duas chamadas eliminadas em todo método.
- **Fora do diff:** nada.

**Rodou:** só leitura dos desenhos e dos consumidores reais (`buffer_cache.h`, `range_sets.h/.inc`,
`vk_graphics_pipeline.cpp`, `maxwell_3d.cpp`). **Não rodou:** harness, mutação, build ou jogo: são desenhos sem código;
Perf-B2 foi demonstrado pelo fluxo já existente, sem repetir suíte. Próximos ids: Perf-B3/D7.

### 9.3.1 CQ3, delta para Perf-B2 (planejador, 2026-11-13; para o revisor, só o ponto bloqueado)

**Perf-B2 aceito:** o teste de 9.2 passava sem a otimização. **Desenho revisto:** a decisão de guardar e comparar os bytes de
uma tabela em buffer (`vk_graphics_pipeline.cpp`, lambda `buffer_handles`: a comparação `cached->bytes ==
buffer_texture_bytes`, a cópia `decoded.bytes = buffer_texture_bytes` e o `compact.Build`) sai para um cabeçalho puro
pequeno, `BufferTableCache`, com a política "tabela de um elemento não guarda nem compara bytes". O cabeçalho conta, por
chamada, os bytes comparados e os guardados. **Teste:** sequência de draws com tabela de um elemento e de vários: para um
elemento, bytes comparados e guardados em zero e o handle novo quando o registro muda; para vários, o comportamento de hoje
(reaproveita com bytes iguais, decodifica com bytes diferentes). **Mutação que fecha Perf-B2:** a política volta a guardar e
comparar para um elemento; o contador de bytes guardados sai de zero e a asserção cai.
**Perf-D6 aceita:** a leitura coerente do registro (`prepare_buffer_table`: faixa, download do que a GPU escreveu) e o
`DecodeTableElements` (limites, exclusões, views nulas) continuam em todo draw; só o guardar/comparar sai.
**Ganho:** pequeno e não medido (a comparação e a cópia de um registro por draw); entra na fila atrás de C-2 e P-2a.

### 9.4 Relato: CQ4 e CQ5 implementados (subagente codador, conferido só pelo planejador; 2026-11-13; `21a2b44a`, `33f190af`)

**Sem revisão do revisor (autorização do usuário, `native-shader-gaps.md` S15.69): pendente antes do `main`.** Fechamento
das deixas: Perf-D4 aceita (a classe encaminha a interface inteira usada, inclusive `ForEachInRange`); Perf-D5 aceita (o
`Subtract` não consulta a árvore por página).

- **CQ4 (`21a2b44a`):** `common/page_filtered_range_set.h` embrulha o `RangeSet` com um bit por página de 4 KiB (512 KiB,
  alocado no primeiro `Add`); `gpu_modified_ranges` só muda de tipo. **Desvio aceito:** no `Subtract`, as páginas cobertas
  inteiras têm o bit zerado sem consulta e só as duas pontas voltam à árvore; o mapa fica exato por página. Consulta além
  dos 34 bits vai direto à árvore. O gancho do `list_diag` recebe o conjunto exato. A linha de estatísticas ganha
  "answered by the page map".
- **CQ5 (`33f190af`):** `engines/front_method_class.h`, tabela `constexpr` de um byte por método; os `switch` antigos ficam
  congelados no teste como oráculo.
- **Harness novo `tools/cq-harness`** (nenhum existente servia; tabela da seção 6 do `AGENTS.md` atualizada): CQ4 7 casos,
  48.055 asserções (oráculo diferencial, `Subtract` do espaço inteiro com teto de consultas); CQ5 1 caso sobre os 3.584
  métodos; 11 mutações derrubadas; `-O2` e ASan+UBSan. `msvc-check` 0 achados; gabaritos de `buffer_cache.h` instanciados
  num `clang -fsyntax-only`.
- **Conferência do planejador:** leitura de `page_filtered_range_set.h` inteiro (invariante no `Add`, no `Subtract` e na
  consulta).
- **Rodada:** `windows-pending.md`, linha "CQ4 e CQ5".

### 9.5 Parecer do delta CQ3 e dos diffs CQ4/CQ5 sobre `84d19a3` (revisor, 2026-11-14)

**Veredito:** delta do desenho CQ3 `aprovado` (**Perf-B2 fechado no desenho**); diffs CQ4/CQ5 `aprovado`.
[B] novos abertos: nenhum. CQ3 ainda precisa do fechamento do planejador e de implementação; este parecer não
aprova código que ainda não existe. Caixa 13/15; 9.3.1 e relato 9.4.

(Verificado por leitura) CQ3 agora mede o que a otimização elimina: bytes guardados/comparados, em vez de só o
handle final; restaurar o cache de um elemento faz a asserção de zero cair. Mantém leitura coerente e decodificação.
CQ4 mantém o RangeSet como autoridade, bits exatos por página, Subtract apaga páginas completas e só recalcula as
pontas, consultas além do mapa vão à árvore. Gancho de ListDiag recebe o conjunto exato, sob o lock que já havia.
CQ5 conserva a classificação dos dois switches em tabela constexpr; a guarda NUM_REGS permanece antes da leitura.

- **[D] Perf-D7:** ganho de CQ4/CQ5 e custo de manter o mapa não foram medidos por esta revisão. Os 48.055 asserts
  e 11 mutações de 9.4 são evidência relatada de correção, não ganho de tempo. Medida no lote Windows existente.
- **[D] Perf-D8:** cauda automática do perf-report precisa de conferência do trecho para decidir a meta; compilação
  pode entrar e travada longa pode sair pelo corte de duas taxas baixas. Triagem útil, não janela escolhida pelo jogo.
  Leitura da ferramenta e restante das mecânicas em `history/reviewer-2026-11-14.md` 3.
- **Fora do diff:** nenhum crítico novo nos memos/RangeSet desta peça; CQ2 tem parecer próprio em 7.9.53.

**Rodou:** só leitura, contagens e mutações dos relatos conferidas. **Não rodou:** harness, mutações, perfil,
MSVC ou jogo já relatados. Nenhuma medida de desempenho nova. Próximos ids: Perf-B3/D9.
