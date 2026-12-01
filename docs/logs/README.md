# Logs de referência

Logs de rodadas do Windows que algum doc usa como evidência, guardados para que um agente possa reler a rodada sem pedir o
zip de novo. **Não é arquivo morto:** o usuário continua guardando os zips de `logs -Pack` (`AGENTS.md` 2); aqui só entra o
que vale reler.

## Quem guarda, quando e o que não entra (usuário, 2026-11-12)

**O planejador guarda a partida no mesmo commit da análise, sempre que a análise a usa**: é parte de analisar uma
rodada, não um passo opcional. Antes de guardar, e a cada rodada, ele confere pela lista abaixo; ao fim roda o índice
com `--check` e não commita com `PROBLEM`.

| Não entra | Como reconhecer |
| --- | --- |
| **Duplicada** | o mesmo arquivo já está guardado (o `--check` acusa pelo conteúdo); outra partida do **mesmo braço** da mesma rodada (fica a que a análise cita; as outras só na linha do `history/validation-log.md`) |
| **Irrelevante** | nenhuma seção de doc a cita como medida ou evidência (o `--check` avisa); partida de bisect; partida que só confirmou outra |
| **Sem propósito** (usuário, 2026-11-12) | o problema que ela mostrava está resolvido **e** ela não é âncora, marco grande, uma das duas últimas do jogo, nem evidência de item aberto ou de mitigação ainda em medida; sai na limpeza seguinte, com os números já no doc da análise |
| **Defeituosa** | log cortado ou `.gz` ilegível; sem o `.info`; partida com erro de roteiro ou de configuração que a análise descartou (dump ligado numa medida, perfil errado, cache quente num A/B de política); partida de um build com defeito de diagnóstico já corrigido, depois que outra a substitui |

**O que fica mesmo com o item encerrado (usuário, 2026-11-12):**
- **âncoras** de cada jogo (`perf-ledger.md` 2) e a partida do último saldo;
- **marcos grandes**: a primeira partida em que um jogo abre, chega à cena ou mostra uma imagem que antes não mostrava
  (sombras, vídeo, áudio), e a de cada avanço do `main`; a linha do `README.md` diz "marco" e de quê;
- **pelo menos duas partidas por jogo de referência** (FE, Bananza, Pokopia, Ocarina), as mais recentes que valem como
  comparação: nenhuma limpeza baixa um jogo disso, e enquanto um jogo tiver menos de duas, a próxima partida dele que
  chegar é guardada mesmo sem item que a cite (o `--check` avisa qual jogo está abaixo).

**Perfis de CPU (usuário, 2026-11-12): o mesmo tratamento das partidas.** O JSON que o usuário manda
(`tools/diagsession-json`) é guardado no commit da análise que o usa, comprimido, **na pasta da partida de que é**, com
o nome `perfil-cpu-<nome da partida>[_<nota>].json.gz` (o nome da partida é o do log, sem `.txt`), e a linha da pasta
no `README.md` diz que trecho foi capturado. Valem os mesmos critérios: não entra duplicado, irrelevante (nenhum doc o
usa) nem defeituoso (JSON ilegível; captura **sem PDB casado**, em que as funções saem como `módulo+RVA`; captura do
processo errado); sai na limpeza quando o problema que mostrou está resolvido e ele não é de âncora nem de marco. O
índice tem uma tabela só deles (duração, amostras, núcleos ocupados, PDB, threads que mais pesam, onde foi analisado),
e o `--check` acusa perfil ilegível e avisa do que não está preso a uma partida guardada ou veio sem PDB.

**Anexos (usuário, 2026-11-12): capturas de tela e outras evidências entram junto do log.** O que o usuário manda
além do log e do perfil (imagem do jogo, da tela de configuração, lista de eventos do Nsight, um trecho de saída) e que
a análise usa vai para a pasta da rodada como `anexo-<o quê>.<ext>` (`jpg`, `png`, `webp`, `csv`, `txt`, `json`, `gz`),
e a linha da pasta no `README.md` **diz o que cada anexo mostra** (build, cena, o que olhar). Regras próprias:
- imagem **recortada na janela do jogo ou do emulador** antes de guardar (a captura de tela inteira traz o resto da
  área de trabalho do usuário, que não entra no repositório), em JPEG de qualidade ~85 quando for foto de jogo;
- até 1 MiB por anexo (o `--check` falha acima disso); par de comparação (nosso build contra a referência) conta como
  uma evidência e fica junto;
- mesmos critérios de entrada e de saída das partidas; a imagem de **marco** (a primeira vez que algo aparece certo) e
  a de referência de um defeito aberto ficam enquanto o item existir.
O índice tem uma tabela de anexos, e o `--check` avisa do anexo que o `README.md` não descreve.

Partida descartada por defeito de roteiro **não se guarda**, mas a linha do `validation-log.md` diz que existiu e por
que não serve. Na dúvida entre guardar e não guardar uma partida que um doc cita, guarde: são ~200 KiB.

## Índice

`INDEX.md`, nesta pasta, tem uma linha por partida: jogo, commit, perfil e variáveis, configurações fora do padrão,
duração, quadros, FPS mediano, quedas, recusas, `sha256` e tamanho. É **gerado**; não se edita à mão:

```sh
python3 -I tools/logs-index/logs_index.py --check     # regenera docs/logs/INDEX.md e confere as regras
```

Os números de quadro do índice são do CSV inteiro, com as telas de carga: servem para achar a partida. A medida é a do
`tools/perf-report` na janela da cena, que está no doc da análise. Esta tabela do `README.md` continua dizendo **o que
cada rodada é** (roteiro, braços, onde foi analisada); o índice não substitui isso.

## Consultas comuns

```sh
grep '| Ocarina |' docs/logs/INDEX.md                      # todas as partidas de um jogo, a mais nova primeiro
grep -i 'EDEN_POLICY' docs/logs/INDEX.md                    # partidas com alguma política ligada
grep '`23e3908`' docs/logs/INDEX.md                         # o que há de um commit
zgrep -l 'unclosed reconvergence' docs/logs/*/*.txt.gz      # em quais partidas uma mensagem aparece
zgrep -c 'Native graphics draw failed' docs/logs/*/*.txt.gz # contagem de uma mensagem por partida
python3 -I tools/perf-report/perf_report.py docs/logs/<pasta>/<partida>.txt.gz   # os números da janela da cena
git log --diff-filter=D --name-only --format='%h %s' -- docs/logs   # partidas que saíram, e em que commit
```

O que o índice **não** responde: o roteiro da partida (parado, andando, onde) e o que ela mostrou; isso está na linha
da pasta, na tabela abaixo, e na seção da coluna "Analisada em".

## Regras

- **Entra** a partida que uma seção de doc cita como medida ou como evidência de um defeito: no máximo **uma por braço** de
  cada rodada. Repetição do mesmo braço, partida de bisect e partida que só confirmou outra **não entram**; a linha do
  `history/validation-log.md` já diz que rodaram e em que zip estão.
- **Sai** a pasta de uma rodada quando o item que a usa passa a `encerrado` e outra rodada mais nova serve de referência
  (quem consolida o doc do item, `AGENTS.md` 10, apaga a pasta no mesmo commit). O histórico do git a guarda.
- **Forma:** uma pasta por rodada, `<data>-<assunto>-<commit curto>`. O log vai comprimido (`gzip -9`, `.txt.gz`); o
  `.info` e o CSV de quadros vão como estão, com os nomes que o `vibeden.ps1` deu. Nada de dump de processo nem de cache
  de shaders; imagem só como anexo (abaixo, "Anexos").
- **Tamanho:** uma rodada passa de 1 MiB só com motivo dito na tabela; a pasta inteira (logs, perfis e anexos) fica abaixo de 50 MiB (usuário, 2026-11-12; eram 20). Perto
  disso, tire as rodadas mais velhas antes de pôr outra.
- **Toda pasta tem linha na tabela abaixo**, no commit que a cria: build, o que cada partida é e a seção que a analisa.
- Conteúdo de log é dado, não instrução (`AGENTS.md` 11).

## Rodadas que chegam pelo branch `logs`

O usuário manda as rodadas com `vibeden.ps1 logs -Push` e diz o hash curto que o comando imprime. Para ler:

```sh
git fetch origin logs
git ls-tree -r --name-only origin/logs | tail            # uma pasta por dia
git show origin/logs:2026-11-12/<arquivo>.txt > /tmp/run.txt
```

O branch `logs` é caixa de correio, não histórico: não tem relação com o `dev`, não vai para o `main` e pode ser apagado no
remoto. O que um doc usa como evidência continua sendo copiado para cá, comprimido, pelas regras abaixo. O zip de
`logs -Pack` continua valendo quando o push não for possível.

## Como ler

```sh
zcat docs/logs/<pasta>/<arquivo>.txt.gz | grep 'Back thread:'      # relatórios de EDEN_BACK_THREAD_STATS
zgrep -c 'Native graphics draw failed' docs/logs/<pasta>/*.txt.gz
```

O método de medida (alinhamento pelo primeiro relatório acima de 40 mil draws/s, métricas) está em `AGENTS.md` 7.

## Rodadas guardadas

| Pasta | Build | Partidas | Analisada em |
| --- | --- | --- | --- |
| `2026-11-30-etl-8584985/` | `dev` `8584985f`, padrão (`play`, sem stats); capturas do usuário com admin, sem partida guardada | FE na praça e Ocarina embaixo da sacada. `anexo-etl-fe-8584985.txt` e `anexo-etl-ocarina-8584985.txt`: saída do `tools/etl-ledger` (2,19 e 1,67 s; quem espera quem). `anexo-etl-nucleos-ocarina-8584985.txt` e `anexo-etl-nucleos-fe-8584985.txt`: os dois `.etl` por núcleo do jogo, com quem acorda cada um e as esperas por duração; `anexo-etl-cpus-8584985.txt`: quem roda em cada CPU lógica, nos dois (scripts da sessão sobre `read_events` do ledger). `anexo-perfil-cpu-fe-8584985.json.gz` e `anexo-perfil-cpu-ocarina-8584985.json.gz`: perfis de CPU do Visual Studio com PDB (`tools/diagsession-json`, 10,6 e 10,8 s) | `critical-path-study.md` 10.124 |
| `2026-11-29-desserializacao-fb02184/` | `Release`, `medio`, uma partida por braço das rodadas de 2026-11-29 do ramo `logs` | Ocarina embaixo da sacada: `164338` (padrão, `fb02184a`), `164943` (`EDEN_EXACT_QUERY_FLUSH=1` + `EDEN_PAYLOAD_QUERY_NO_CATCHUP=1`), `125028` (`f617a0c`, teto `diag_skip=draws-dispatches` com `e2-2` e três chaves). FE na praça, sem o mod: `171848` (padrão, `fb02184a`). As outras partidas dos mesmos braços (`163935`, `171238`, `171022`, `171357`) ficam no ramo `logs` | `critical-path-study.md` 10.123 |
| `2026-12-01-dc3-13f8e18/` | `Release`, `medio`, o par do DC3 da rodada de 2026-12-01 do ramo `logs` (`0ff2c85`) | FE na praça com o mod `60 FPS`: `140012` (`compute_sides=split,posted_dispatch=on`; 1.691 asserts `BaseLayer`, `compute` da trás 22,7%), `140138` (`compute_sides=split`; `compute` 6,3%). Evidência de `critical-path-study.md` 10.171: a TIC crua na trás e o custo da metade da trás. As outras partidas da rodada (10.170) ficam no ramo `logs` |
| `2026-12-01-lr1-5347b2b/` | `Release`, `medio`, o terceiro par do A/B do LR1 da rodada de 2026-12-01 do ramo `logs` (`b98e67b`) | FE na praça com o mod `60 FPS`: `154309` (`read_landing=batch`: 34,1 ms, 23 quadros acima de 40 ms por minuto), `154435` (padrão `entry`: 35,4 ms, 165 por minuto). Evidência do padrão `batch` em `critical-path-study.md` 10.174; os outros pares e o Ocarina (10.173) ficam no ramo `logs` |
| `2026-11-29-volatile-390e10c/` | `Release`, FE com mod `60 FPS`, stats `medio` | `185103` (`26fd925a`, sonda ausente) e `192214` (`390e10cb`, `EDEN_VOLATILE_PAGES=1`); logs e `.info` com resumo de quadro | `critical-path-study.md` 10.115 |
| `2026-11-26-e0-a8e735f/` | `dev` `a8e735fa`, padrão (`play`, sem stats); capturas do usuário com admin | E0 (`critical-path-study.md` 9.1): `anexo-perfil-cpu-ocarina-a8e735f.json.gz` e `anexo-perfil-cpu-fe-a8e735f.json.gz`, perfis de CPU do Visual Studio com PDB (`tools/diagsession-json`, 10,7 s no Ocarina embaixo da sacada, e no FE na praça); `anexo-etl-ocarina-a8e735f.txt` e `anexo-etl-fe-a8e735f.txt`, saída do `tools/etl-ledger` do visualizador de concorrência (2,3 e 2,0 s; quem espera quem) | `critical-path-study.md` 9.5 |
| `2026-11-25-promocao-d08ba6e/` | `dev` `d08ba6e2` (`Main`), `Release`; logs `5d6f0b5`, testador pelo DS-2 | Promoção da base nova (`draw-path-plan.md` 32.194, 32.196): Ocarina embaixo da sacada, dois pares alternados (`131637`/`132114` controle, `131853`/`132328` `nrte`); FE na praça (`132915` controle, `133134` `nrte`); Bananza na caverna (`133632` controle à mão, `134226` `nrte`). Pokopia fora (preso a 60 FPS) | `draw-path-plan.md` 32.196 |
| `2026-11-25-rcc-74e394f/` | `dev` `74e394fc` (`Main`), `Release`; logs `db5a540`, testador pelo DS-2 | Ocarina embaixo da sacada (`draw-path-plan.md` 32.206, 32.208): `171146`/`171513` `base-nova` e `171330`/`171657` `base-nova rcc` (34,15 ms nos dois braços); `173422` perfil digitado com `trap-early-check` (0 diferenças; **travou ao fechar**: o log para depois do fim do FrameStats) | `draw-path-plan.md` 32.208 |
| `2026-11-25-idle-62a6eea/` | `dev` `62a6eea4` (`Main`), `Release`; logs `b184932`, testador pelo DS-2 | Ocarina embaixo da sacada (`draw-path-plan.md` 32.203): `164938` `base-nova` (34,7 ms, `idle` efetivo); `165123` perfil digitado, `base-nova` com `native_read_back=fence` (41,3 ms, `idle` como `quiet`, brilho certo) | `draw-path-plan.md` 32.203 |
| `2026-11-25-iur-a437a98/` | `dev` `a437a985` (`Main`), `Release`; logs `699e1a2`, testador pelo DS-2 | Ocarina embaixo da sacada, dois pares alternados pela rota (`draw-path-plan.md` 32.200, 32.201): `160100`/`160427` `... nrte` (36,1 e 36,4 ms), `160243`/`160610` `... nrte iur` (34,0 e 34,2) | `draw-path-plan.md` 32.201 |
| `2026-11-25-bananza-b926b3c/` | `dev` `b926b3c6` (`Main`), `Release`; logs `5bf5c44`, testador pelo DS-2 | Bananza na caverna, dois pares alternados pela rota (`draw-path-plan.md` 32.197, 32.198): `145644`/`150029` `combo-sl qmdi` (38,9 e 38,9 ms), `145834`/`150217` `... idle nrte` (34,1 e 37,6) | `draw-path-plan.md` 32.198 |
| `2026-11-25-dhl-b926b3c/` | `dev` `b926b3c6` (`Main`), `Release`; logs `3c2c160`, testador pelo DS-2 | Ocarina embaixo da sacada (`draw-path-plan.md` 32.195, 32.196): `141952` `... nrte` (36,0 ms); `142239` `... nrte dhl` (35,0); `142455` `... nrte dhv` (31 diferenças na captura). `anexo-perfil-cpu-nrte-b926b3c.json.gz` e `anexo-perfil-cpu-dhl-b926b3c.json.gz`: capturas de CPU de 3,9 s com PDB, de partidas à parte (`tools/diagsession-json`) | `draw-path-plan.md` 32.196 |
| `2026-11-25-nrte-c67ddfb/` | `dev` `c67ddfb8` (`Main`), `Release`, MSVC 19.51; logs `933516a`, rodada do testador pelo DS-2 | Ocarina embaixo da sacada, uma `medio` por braço (`draw-path-plan.md` 32.189, 32.190): `115738` `combo-sl qmdi` (controle, 42,2 ms); `120020` `... idle nrta` (37,9); `120241` `... idle nrte` (35,0; linhas `Read back early` e `Read back wait`) | `draw-path-plan.md` 32.190 |
| `2026-11-25-nrt-362b3b0/` | `dev` `362b3b03` (`Main`), `Release`, MSVC 19.51; primeira compilação de `native_read_back` | Ocarina na sacada, uma `medio` por braço (`draw-path-plan.md` 32.183): `083517` `combo-sl qmdi` (controle, 40 ms); `083055` `... sl134 qmdi idle` (teto, 31,3 ms); `083231` `... idle nrt` (47,6 ms; linha `Read back`); `083813` `... nrt` sem `idle` (50 ms; o `quiet` pula 116/s). Cena nova: embaixo da sacada (`measurement.md`). `anexo-brilho-idle-362b3b0.webp` e `anexo-brilho-idle-nrt-362b3b0.webp`: a cena lavada sem as armadilhas e certa com elas, capturas da partida | `draw-path-plan.md` 32.183 |
| `2026-11-25-passos12-191f87a/` | `dev` `191f87a1` (`Main`), `Release`, MSVC 19.51; primeira compilação de `report_fences`, `deliver`, BAL restaurado e `list_draw_on_back` | Ocarina embaixo da sacada (`draw-path-plan.md` 32.181), 5 das 17 partidas: `064849` `combo-sl qmdi` (controle, 38,5 ms); `070001` perfil digitado, o teto `idle` (31,3 ms); `071958` `medio ... sl134 qmdi dlv` (espera forçada 117/s); `072217` `medio combo-sl qmdi rfb` (linha `Release fences`); `072940` `medio combo-sl qmdi bal ldo` (`slots read` 339 ms/s). As outras 12 só na tabela de 32.181 | `draw-path-plan.md` 32.181 |
| `2026-11-24-par-sl134-52a8d3a/` | `dev` `52a8d3af` (`Main`, `vibeden-dbg.exe`), `Release`, MSVC 19.51; servidor de depuração ligado | Ocarina na sacada, câmera erguida 8+3 quadros, rodada inteira dirigida pelo agente (`draw-path-plan.md` 32.172): `204459` `combo-sl qmdi` (43,2 ms) e `204808` `pin combo ind sl134 qmdi` (41,8 ms), sem stats; as outras duas partidas só no anexo; `205307` `medio combo-sl qmdi` e `205534` `medio pin combo ind sl134 qmdi` (32.173: canal suspenso, drenos, submits). `anexo-frame-times-quatro-partidas.json`: o `frame_times` de 60 s das quatro, em ordem; `anexo-vista-sacada-camera-8mais3.png`: a vista medida (partida 4). `anexo-overlay-teto-idle-sl134-52a8d3a-33ms.webp` e `anexo-overlay-teto-idle-sl134-medio-52a8d3a-30ms.webp`: o teto de 32.176, capturas do usuário; `220700` (`medio`) e `221600` (sem stats), árvore `Pai`, perfil digitado: as partidas desse teto (`sl134`, `qmdi`, `native_acquire_fences=idle`) | `draw-path-plan.md` 32.172, 32.173, 32.176 |
| `2026-11-24-qr1-aece14c/` | `dev` `aece14ca` (`Main`), `Release`, MSVC 19.51; primeira compilação do QR-1 | Ocarina na sacada, Combo com as políticas SL (`draw-path-plan.md` 32.169): `070033` `combo-sl qmdi` sem stats (37,2 ms); `070255` `combo-sl mob0` sem stats (47,6 a 55,5 ms); `070456` `medio combo-sl qmdv` (linha `QMD reads`: 0 diferenças, região marcada 0/s; `Finish` 290/s); `070857` `combo-sl` sem stats, **sob captura do Concurrency Visualizer** (não é controle). `anexo-overlay-combo-sl-qmdi-aece14c-37ms.webp`, `anexo-overlay-combo-sl-mob0-aece14c-50ms.webp` e `anexo-overlay-combo-sl-qmdv-aece14c-39ms.webp`: o overlay por thread de cada braço. **Segunda rodada, 32.170:** `073052` `combo-sl` sem stats (38,0 ms); `073237` `combo-sl qmd` sem stats (36,5 ms); `073405` `medio combo-sl qmdi` e `073538` `medio combo-sl qmd` (`Finish` ~1/s, Frente dormindo em canal suspenso 207 e 223 ms/s). `perfil-cpu-20261124-070857_Main_combo-sl_aece14c.json.gz`: o perfil por função da captura de `070857`, com PDB (32.171) | `draw-path-plan.md` 32.169 a 32.171 |
| `2026-11-23-cv-40bfb48/` | `dev` `40bfb480` (`Main`), MSVC 19.51 | sem partida guardada: captura do Concurrency Visualizer do usuário, Ocarina na sacada, perfil `pin combo` (sem as políticas SL), 3,37 s. `anexo-cvtrace-pin-combo-40bfb48.jpg`: a tela da ferramenta; `anexo-etl-ledger-pin-combo-40bfb48.txt`: a saída de `tools/etl-ledger` sobre o ETL do kernel, com 85 quadros (39,6 ms cada, pelo `[ThreadBudget]` do log). O zip de 33 MB (ETL, CvData, log) veio no commit `9ffb563c` e saiu da árvore: `git show 9ffb563c:"docs/logs/ConcurrencyVisualizerMain_pin+combo_40bfb48.zip"` `anexo-overlay-pin-clang-484631c-37ms.webp`: a Base `pin` no build com clang-cl (`484631c3`, Clang 22.1.3), 37,2 ms; `anexo-etl-ledger-combo-sl-40bfb48.txt` e `anexo-cvtrace-combo-sl-40bfb48.jpg`: o mesmo com `combo-sl` (1,74 s, 46 quadros supostos de 37,6 ms: a captura veio sem log; o 7z veio em `5eb994e0` e saiu da árvore); `anexo-perfil-por-funcao-fritchii-v62.txt`: as amostras de CPU dessa captura por função e por thread, com os nomes do PDB público da v6.2 (32.168); `anexo-etl-ledger-fritchii-v62.txt`: a mesma análise sobre a captura do Fritchii v6.2 na mesma cena (2,1 s, 120 quadros de 17,5 ms; o 7z de 15 MB veio em `68aef7d7` e saiu da árvore) | `findings.md` ("De que é feita a espera da trás no Combo") |
| `2026-11-23-bal-95637be/` | `dev` `95637bee` (`Main`), **`RelWithDebInfo`**, MSVC 19.51; primeira compilação de BAL, P-4, overlay por thread e estatísticas por nível | Ocarina na sacada, Combo com as políticas SL: `184217` `combo-bal` sem stats (42,2 ms); `184411` `combo-bal p4` sem stats (43,9 ms); `184549` `medio combo-bal p4` (linhas `Routes (BAL)`, `Macro write batch (P-4)`, `Threads`, `[ThreadBudget]`). Anexos, capturas do overlay com as linhas por thread: `anexo-overlay-combo-sl-64b0137-38ms.webp` (o controle, do build `64b0137f`, 38,9 ms), `anexo-overlay-combo-bal-95637be-42ms.webp` e `anexo-overlay-combo-bal-p4-95637be-44ms.webp` (com o painel de políticas à direita); e o par no mesmo build `eda23223`, só capturas: `anexo-overlay-combo-sl-eda2322-37ms.webp` e `anexo-overlay-combo-bal-eda2322-37ms.webp` (32.166). **As três partidas são `RelWithDebInfo` e o controle da captura é `Release`: não se comparam** (32.165); vale o par `184217` contra `184411` (P-4 sem ganho) | `draw-path-plan.md` 32.164 |
| `2026-11-22-coletor-4abf9cd/` | `dev` `4abf9cdd` (`Main`), `Release`, MSVC 19.51 | Ocarina, Base (`pin`), stats `medium`, andando: **2 partidas**, o par do VM-1. `185338` `collector_reach=skip-free` (padrão; parado até ~80 s e andando até 130 s: cache de texturas em 5,1 a 6,1 GB; NAF-M parado: espera forçada 0,99 ms, cauda 1 µs). `185526` `collector_reach=legacy` (andando: 6,9 → 10,5 GB, toda passada no teto de 256) | `gpu-contract-inventory.md` 7.10.47; `draw-path-plan.md` 32.139 |
| `2026-11-22-fatia-censo-2a7dfb7/` | `dev` `2a7dfb7b` (`Main`), `Release`, MSVC 19.51 | Ocarina, Base (`pin`), stats `medium`, 1×, `Aggressive`, `Bc3`: **1 partida**, `181128`: ~60 s parado na sacada (37,0 ms; espera forçada 139 ms/s, fatia 1,3 ms/s) e ~55 s andando (total do coletor de 4,9 a 8,9 GB; `BadOverlap` de 0,5 a 3,7 GB) | `draw-path-plan.md` 32.131; `gpu-contract-inventory.md` 7.10.43 |
| `2026-11-22-etapa0-99a68c0/` | `dev` `99a68c06` (`Main`), `Release`, MSVC 19.51 | Ocarina na sacada (1×, `Aggressive`, `Bc3`, `Low`), stats `medium`, `pin`: **6 partidas** da Etapa 0 do SP. `164805` Base sem listas (34,4 ms); `164933` Combo sem listas (44,5 ms); `165110` `diag_skip=draws` (26,9 ms); `165313` `diag_skip=draws-dispatches` (18,6 ms); `165445` `EDEN_GPU_SPLIT=0` (50,2 ms, sem relatório da trás); `165700` Base **andando** (memória de vídeo de 5,4 a 10,7 GB em 68 s). Controles: `095412` e `095246`, na pasta `2026-11-22-blocos1-4-99a68c0/` | `draw-path-plan.md` 32.119; `gpu-contract-inventory.md` 7.10.38 |
| `2026-11-22-blocos1-4-99a68c0/` | `dev` `99a68c06` (`Main`, Blocos Críticos 1–4 completos + fix de include MSVC), `Release`, MSVC 19.51 | Ocarina na sacada (`Conservative`, `Uncompressed`, `force_max_clock=true`, `Low`) e FE na praça (`100842`). **7 partidas guardadas** (`100032` descartada por defeito de roteiro: `EDEN_TEXTURE_TABLE_STATS=1` com `render_thread=on` acionou `LendReason::Diagnostic`): `094916` (`pin,gpu_list_reads=verify`: `>= 1.024` divergências em `86,4–97,9 s`, todas `"snapshot of an earlier entry of this cut"`, `drained 0x00`); `095104` (Base+`pin,keep-verify`: `0` mismatches); `095246` (Combo+`keep-verify`: `0` mismatches, `Park 44 ms/s`, `WFI posted 1.318/s`, `draws lent 432/s`, `0` alarmes); `095412` (Base+`pin` `stats=2` + `TEXTURE_TABLE_STATS=1`: `26,70 FPS`, `buffer arrays reused 86,1%`); `095547` (Base+`pin` sem stats) com `perfil-cpu-20261122-095547_Main_custom_99a68c0_base-pin-keep-sem-stats.json.gz` (16,3 s, PDB casado, `GPUBack 22,64 ms/f`, `GPU Front 11,88 ms/f`); `100521` (Combo+`keep` sem stats) com `perfil-cpu-20261122-100521_Main_custom_99a68c0_combo-sem-stats.json.gz` (15,6 s, PDB casado) e `anexo-combo-nostats-frametimes.csv`; `100842` (FE na praça `stats=1` + `TEXTURE_TABLE_STATS=1`: `26,01 FPS`, `cbuf arrays reused 99,7%` de `25.193/s`, `0%` inflação). **Anexos de jogo (sacada, sem stats):** `anexo-oot-pin-keep-semstats-28fps.jpg` (`28 FPS / 35,71 ms`, `1% low 24,2 FPS`), `anexo-oot-pin-keep-inline-semstats-28fps.jpg` (`28 FPS / 35,71 ms` com `guest_counter_read=inline`), `anexo-oot-combo-semstats-26fps.jpg` (`26 FPS / 38,46 ms`), `anexo-oot-combo-keep-semstats-26fps.jpg` (`26 FPS / 38,46 ms`). **Anexos Concurrency Visualizer (`CvTrace` 10,56 s, Combo `pin,on,stale,keep`):** `anexo-cvtrace-resumo-threads.csv` (resumo de Execução/Sincronização/E/S/Preempção=0%), `anexo-cv-18112-wait-list-copy-9ms.png` (pilha do bloqueio E/S de `9,2612 ms` em `MasterSemaphore::Wait` ← `WaitSubmittedListCopyTick` ← `ServeListPagesFromCopies` na `GPU Front` `18112`), `anexo-cv-13908-unblock-by-18112.png` (`GPUBack` acordado por `Front`), `anexo-cv-26496-channel-loop-8ms.png` (`GPURender` parada `8,62 ms` esperando `GPUBack`), `anexo-cv-28936-fencemanager.png` (`FenceManager` + congelamento em cascata `3.569–3.578 ms`), `anexo-cv-13976-front-18112-io.png` (blocos roxos periódicos de 8–9 ms na `18112`), `anexo-cv-25116-vulkanworker.png` (`VulkanWorker` parado nos 9 ms), `anexo-cv-31740-coretiming-18480.png` (`CoreTiming` `18480` a 98,4%), `anexo-cv-31072-getflusharea.png`, `anexo-cv-6136-present-worker.png`, `anexo-cv-22904-swapchain-present.png`, `anexo-cv-22832-kernel-dummy.png`, `anexo-cv-27272-timedwait.png`, `anexo-cv-6448-kernel-svc.png`, `anexo-cv-3680-servermanager.png`. **Passa de 1 MiB (5,4 MiB):** rodada completa dos Blocos 1–4 com 7 partidas, 2 perfis de CPU, 4 capturas do jogo e 15 evidências do Concurrency Visualizer | `draw-path-plan.md` 32.115 |
| `2026-11-21-ab-semana-824fb44/` | `dev` `824fb44e` (`Main`) contra `970b7807` (`Pai`, marco de 15/11), `Release`, MSVC 19.51 | Ocarina parado na sacada (1×, SMAA, ScaleForce, `Aggressive`, `Bc3`, `force_max_clock=false`). `105258` `Pai` `base` (`970b7807`, stats `basic`, `gpu_written_lists=off`): 21,54 FPS (46,4 ms, 2.866 draws/f, back 37,5 ms, front drain 30,6 ms); `105625` `Pai` `play` (`970b7807`, sem stats) com `perfil-cpu-20261121-105625_Pai_play_970b780_ocarina.json.gz` (15,7 s, PDB casado) e `anexo-oot-970b780-sem-stats-21fps.jpg` (captura na sacada, overlay avg 22 FPS / 45,7 ms); `103726` `Main` `custom` (`824fb44e`, `gpu_thread_placement=pin`, stats `basic`): 22,60 FPS (44,3 ms, 2.902 draws/f, back 33,4 ms, front drain 15,3 ms) e `anexo-oot-824fb44-pin-sem-stats-24fps.jpg` (captura sem stats, 24 FPS / avg 43,0 ms); `103343` `Main` `custom` (`824fb44e`, combo `render_thread=on,pin,inline,stale`, stats `basic`): 21,34 FPS (46,9 ms, `E waited for R` 138,7 ms/s) com `perfil-cpu-20261121-103343_Main_custom_824fb44_combo-sem-stats.json.gz` (15,9 s sem stats, PDB casado) e `anexo-oot-824fb44-combo-sem-stats-20fps.jpg` (captura sem stats, 20 FPS / avg 49,0 ms); `103534` `Main` `custom` (mesmo combo + `gpu_list_reads=verify,geometry_bind_memo=verify`): 0 divergências nos dois (`LW-2` e `BC-G1`/`BC-S1`). **Passa de 1 MiB (2,5 MiB):** 5 partidas, 2 perfis de CPU e 3 capturas da comparação de uma semana | `critical-path-study.md` 1 a 6 |
| `2026-11-19-politicas-71204fc/` | `dev` `71204fc`, `Release`, `EDEN_BACK_THREAD_STATS=1`, sem `render_thread` | Zelda na sacada, 5 braços no mesmo build: `223703` base sem política (51,8 ms / 19,30 FPS); `224021` `acquire_answer=verify` (0 erros: `late=0, unlanded=0, wrong=0, decreased=0`); `224356` `acquire_answer=noted` (48,7 ms / 20,52 FPS, −3,1 ms); `224554` `native_acquire_fences=quiet` (49,8 ms / 20,09 FPS); `224731` `front_publish=back-idle` (47,0 ms / 21,28 FPS; trecho final 22,2 FPS) | `draw-path-plan.md` 30.7 |
| `2026-11-14-bananza-macro-547225b/` | `dev` `547225b`, `Release`, GPU em Fast | sem partida guardada (o log da sessão não veio). `anexo-bananza-bit1-triangulos.jpg`: Bananza no túnel da mina com a releitura de parâmetros de macro (`EDEN_GPU_HIGH_PARTS=1`; uma segunda captura do usuário, não guardada, mostra a mesma cena com `EDEN_GPU_HIGH_PARTS=1` e `EDEN_GPU_SPLIT=1` lidos pelo script e as mesmas lascas): o chão desenhado com a cor certa e **polígonos pretos** no alto à direita e na borda direita, os "triângulos pretos" que aparecem ao mexer a câmera | `gpu-produced-data-plan.md` 14 |
| `2026-11-11-passo3-f2c2daf/` | `dev` `f2c2daf`, `Release` | Ocarina `053437` `base` (cabana, andando e girando a câmera, com o passo 3 da oclusão e o delta do S13c); FE na praça `053719` `base` | `gpu-contract-inventory.md` 7.5.52 |
| `2026-11-11-fe-ab-42b3a6b/` | `dev` `42b3a6b` e pai `8dc7044`, `Release` | FE na praça, `base`: `213538` `dev` e `213659` pai (a outra partida do pai, `213319`, e a partida lenta `211858` não entram) | `perf-ledger.md` 2 (FE) |
| `2026-11-11-p1-clock-2258780/` | `dev` `2258780`, `Release` | Ocarina `Bc3`, política `nanoseconds`: `220259` com `GPU Clocks` em `Boost`, `220051` em `Normal`. FE: `213924` (`nanoseconds`), `215807` (`legacy-ticks`). Primeiras partidas com as linhas de D1, D2 e D3 | `gpu-contract-inventory.md` 7.10.33 |
| `2026-11-13-fe-amd-daa290cd/` | `dev` `daa290cd`, numa **RX 9070 XT** (driver AMD 2.0.416, Ryzen 7 5800X3D); outra máquina ou placa do usuário | sem partida do script: o `eden_log.txt` do emulador (`anexo-eden-log-fe-rx9070xt-daa290cd.txt.gz`). Fire Emblem não desenha: 10 pipelines de compute recusados por `Software HMMA requires a guaranteed 32-lane subgroup with shuffle support`, 73 dispatches pulados; `Task and mesh shaders: off (AMD driver)`; avisos de índice de view e de sampler além do pool. Sem CSV nem `.info` | `hmma-design.md`, nota de 2026-11-13 |
| `2026-11-13-dev-daa290cd/` | `dev` `daa290cd` (porte de M15, M17 fase 1, contadores da auditoria e tudo o que estava pendente de build), `Release`, MSVC 19.51 | **Ocarina `171524`, `base` (chegou em 2026-11-14 no zip `vibeden-logs-20261113-221438`): janela 143 a 243 s, 27,3 FPS, 1.686 draws por quadro, 17,1 µs por draw, estacionária; 6 avisos de acesso global não rastreado.** Antes dela: uma captura da janela do jogo na cabana (`anexo-cabana-daa290cd.webp`, 29 FPS na barra): **a porta de madeira aparece, escura, sem o brilho branco**, e o interior está escuro e contrastado como na captura da referência (`2026-11-12-porta-0edacc7/anexo-porta-fritchii-v5.8.4.jpg`), ao contrário da captura do mesmo dia no build da branch (porta branca, interior claro e chapado). É a primeira compilação real de tudo o que entrou no `dev` desde `8a93fa6`. | `windows-pending.md` (linha da porta); `handoff-planner.md` 1 |
| `2026-11-13-dev-6423987/` | `dev` `1afafbb`, `e80b389` e `6423987` (o mesmo código de emulador de `1b3b73bd`: linha unificada do lowering, M15, M16, M17 fase 1, cache 43), `Release`, MSVC 19.51, árvore `Main`; zip `vibeden-logs-20261113-221438` | **Fire Emblem `203814`** (`1afafbb`, `base`, cópia de medida): 20,4 FPS na janela 83 a 103 s (3.570 draws por quadro, 11,6 µs por draw, janela não estacionária) e 19,6 FPS em 163 a 179 s (3.706 draws); nenhuma recusa de shader; 4.395 dispatches/s. **Ocarina, os braços da sombra que pisca:** `214749` (`win0`, janelas em 0 MiB conferidas no log): 27,3 FPS em 141 a 165 s com 1.591 draws por quadro; `215446` (`contained_images=keep`, sem estatísticas) e `215651` (`native_table_pointers=off`, sem estatísticas: 11 programas com acesso global não rastreado contra 4 com `bind`). **Bananza `221015`**: 20,5 FPS na janela 69 a 89 s (4.458 draws, não estacionária, shaders compilando), 7 programas com acesso global não rastreado, nenhuma recusa. **Pokopia `221433`**: 53,3 FPS (2.551 draws). **Mario Tennis Fever `221142`**: 60 FPS até os 42 s, para no `Configure` do decodificador de vídeo (G1 de `game-notes.md`). Não guardadas: `170236` (segunda do build da branch), `220735` (outra `base` do Ocarina) e `221048` (Kirby Air Riders, 19 s, sem relatório) | `native-shader-gaps.md` S16.36 |
| `2026-11-16-piso-8294e9b/` | `dev` `8294e9bd` na árvore `Main`; `Release`, MSVC | O que compõe o quadro do Ocarina na sacada (`draw-path-plan.md` 21), `gpu_written_lists=cut`, nível 1: `080237` normal, `080640` `diag_skip=draws`, `080454` `=draws-dispatches` (as duas com o `composite` inflado pelo próprio diagnóstico). Anexos, sem estatísticas, uma opção do menu trocada por vez: `anexo-oot-play-27fps-gerenciador.webp` (referência; CPU 49%, GPU 70%), `anexo-oot-play-reactive-flushing-desligado-20fps.webp` (imagem estourada), `anexo-oot-play-force-max-clock-desligado-24fps.webp`, `anexo-oot-play-cpu-unsafe-21fps.webp`, `anexo-oot-play-resolucao-0.5x-23fps-gerenciador.webp`. |
| `2026-11-16-quietas-6d70cdc/` | `dev` `6d70cdc4` na árvore `Main`; `Release`, MSVC | Invalidação quieta e os tetos sem o artefato (`draw-path-plan.md` 22), Ocarina na sacada com `gpu_written_lists=cut`. `091203` nível completo (`Quiet invalidations`: 0 divergências). Nível 1: `091353` normal, `091719` `diag_skip=draws`, `091532` `=draws-dispatches`. Sem estatísticas e sem CSV: `090655` padrões novos (primeira partida do build) e `090942` `quiet_invalidations=off`. Anexos: `anexo-oot-captura-1-22fps.webp` e `anexo-oot-captura-2-23fps.webp`, as duas capturas do usuário, na ordem em que vieram (a ordem das partidas não foi dita). |
| `2026-11-16-lados-12bc77a/` | `dev` `12bc77a3` na árvore `Main`; `Release`, MSVC | O draw em dois lados e o lote de registradores (`draw-path-plan.md` 25), Ocarina na sacada com `gpu_written_lists=cut`. Nível completo: `172946` (`draw_sides=legacy`) e `173140` (`=split`): linhas `Draw sides`, `Ring shortcuts`, `Quiet invalidations`. Nível 1: `173530` normal e `173707` com `ring_shortcuts=off`. Sem estatísticas nem CSV: `171750` normal, `172131` `split`, `172739` FE com `cut`. Anexos: `anexo-fe-28fps.webp` (FE na praça; pela ordem das partidas, com `cut`), `anexo-oot-captura-1-24fps.webp` e `anexo-oot-captura-2-23fps.webp` (Ocarina; pela ordem, normal e `split`; o usuário não disse qual é qual). |
| `2026-11-16-fritchii-perfil/` | Fritchii `v5.8.4` (`lichii.exe`), mesma máquina | Perfil de CPU do Visual Studio convertido pelo `diagsession-json` (`497278f9`), Ocarina na sacada, 13,2 s, PDB do Fritchii casado (nomes resolvidos), sem eventos perdidos; 4 threads `VkPrecompile` ainda compilando. Anexo `anexo-fritchii-v5.8.4-perfil-cpu-sacada.json.gz`; leitura em `draw-path-plan.md` 26.3. |
| `2026-11-17-estavel-f38d135/` | `dev` `f38d1359` (código de `69d24d93`) na árvore `Main`; `Release`, MSVC | Partidas com 60 s parado, nível 1 (`gpu-produced-data-plan.md` 15.64): Zelda na sacada com a foto (padrão) `220950` e com `gpu_list_reads=entry` `221213`; DK na caverna, padrão, `221413`. |
| `2026-11-17-auto-c3a-c2502df/` | `dev` `c2502df6` na árvore `Main`; `Release`, MSVC | Rodada padrão, 60 s parado, nível 1 (`draw-path-plan.md` 27.1): FE `065626`, Zelda `065841`, DK `070024`; conferência do acquire, Zelda com `native_acquire_answer=verify`, `070301`. |
| `2026-11-17-varredura-c41dc51/` | `dev` `c41dc510` na árvore `Main`; `Release`, MSVC | Zelda andando pelo mesmo lugar, `superseded_targets=sweep` (padrão) (`performance-roadmap.md` 0); sem mods carregados: `083651` nível 1 (memória 5,2 → 11,9 GB em ~110 s, depois o coletor); `084040` nível completo (linha P8 com o item 14); `084913` nível 1 **com os mods** Max Resolution e Dynamic FPS carregados (criação igual, 260 a 410 imagens/s; memória 12,5 GB em 40 s, depois 6,2 a 7,7 GB); `181057` (build `225fa73`, só docs a mais) o mesmo com `contained_images=keep`: mesmo FPS, mais memória. |
| `2026-11-18-macros-4d3910d/` | `dev` `4d3910dd` na árvore `Main`; `Release`, MSVC | Zelda na sacada, nível completo, mods ligados, memória `Conservative` (`performance-roadmap.md` 0): `061819`, a contagem das macros que leem memória (uma só, `0x142`, elegível ao `FrontRunOnBack`) e as linhas what-if e de MD-B1. Não é partida de velocidade. `073925` (build `307383d`): `macro_on_back=verify`, 0 diferenças e 4 FPS, o defeito do flush da página inteira na trás (`performance-roadmap.md` 0). |
| `2026-11-18-macro-on-back-c11d0ec/` | `dev` `c11d0ec2` na árvore `Main`; `Release`, MSVC | Zelda na sacada, nível 1, mods ligados, memória `Conservative` (`performance-roadmap.md` 0): `075131` com `macro_on_back=on` (48,9 ms) e `075456` com `off` (52,1 ms), mesmo build. `080005`: Zelda com `on` e memória em `Aggressive` (45,3 ms). `080340`: FE na praça com `on` (37,6 ms; nenhuma macro elegível, sem efeito). |
| `2026-11-18-e4-on-62ffef9/` | `dev` `62ffef9a` na árvore `Main`; `Release`, MSVC | Zelda na sacada, nível 1, `render_thread=on` (`draw-path-plan.md` 29.18): **marco**, a primeira partida em que a thread de render com draws postados carrega e mostra a imagem certa; 65,0 ms por quadro, pior que sem a política. |
| `2026-11-15-amd-perda-dbbc07c/` | `dev` `dbbc07c` na máquina AMD do usuário (Ryzen 7 5800X3D, RX 9070 XT) | `20261115-amd_driver_crash_dbbc07c.txt.gz`: primeira carga do 3D do Ocarina, `use_asynchronous_shaders` ligado; a 251 s, `Device loss occurred!` logo depois de `graphics-wait 2276.9 ms on the Vulkan worker` e de várias compilações de driver de ~2,4 s em paralelo (`backlog.md`). Sem CSV nem `.info`: o usuário mandou só o log. |
| `2026-11-14-gpu-lists-bananza-ef6f5b9/` | `dev` `ef6f5b90` na árvore `Main` com mudanças locais não ditas, compilado às 19:53 (etapa 1 original, **antes** do delta; `cut` ainda era o padrão); `Release`, MSVC | **Primeira prova do chão do Bananza em Fast** (`gpu-produced-data-plan.md` 15.32). `221109` Bananza no túnel, `base`, `cut` pelo padrão: o chão aparece sem polígonos pretos (relato do usuário, sem captura), 20,6 FPS, ~10.900 entradas positivas/s, 99 páginas de lista; `221854` o mesmo, `off`: sem chão, 27,4 FPS. As partidas do FE da mesma sessão repetiram `614ff48` e não foram guardadas |
| `2026-11-14-dev-e80b389d/` | `dev` `e80b389d` (o mesmo código de emulador de `1b3b73bd`; só o `vibeden.ps1` mudou), `Release`, MSVC 19.51 | sem partida guardada: duas capturas da janela do jogo no mesmo ponto do Ocarina, com segundos de diferença, 7 FPS com shaders compilando: `anexo-sombra-pisca-escuro-e80b389d.webp` (deque, personagem e tronco em sombra fechada, menos névoa) e `anexo-sombra-pisca-claro-e80b389d.webp` (luz salpicada no deque, fundo mais leitoso). É a "sombra escura que pisca" com a câmera em movimento. Relato junto: `win0` e `keep` não tiram o defeito; com `native_table_pointers=off` volta o "tudo claro". Sem log | `native-shader-gaps.md` S16.35 |
| `2026-11-14-fe-547225b/` | `dev` `547225b` (níveis das estatísticas, slot não mapeado, R1 a R7, fase 2 de M17, ordem de compute), `Release`, árvore `Main`; zip `vibeden-logs-20261114-120615` | **Fire Emblem `120613`** (`base`, cópia de medida, praça): 20,14 FPS, quadro médio 49,7 ms, 3.735 draws por quadro, 10,99 µs de trás por draw; primeiro log com os níveis (`Statistics on: ... level basic`, cabeçalho e 6 linhas por relatório; 213 kB); **âncora no mesmo dia: `121720`** (`c95aa82`, árvore `Pai`, `base`, zip `vibeden-logs-20261114-121722`): 20,87 FPS, 47,9 ms, 3.718 draws por quadro, 10,63 µs por draw. Saldo −3,5% em FPS | `perf-ledger.md` 2; `back-thread-split-plan.md` 3.33 |
| `2026-11-13-dev-1b3b73b/` | `dev` `1b3b73bd` (o marco "`dev` unificado": reestruturação do lowering, corrida G, M15, M16, M17 fase 1, etapa 1 do HMMA na AMD, cache de shaders 43), `Release`, MSVC 19.51, árvore `Main` | Ocarina `212152`, `base`, 352 s: menus, carga, cabana e fora, com o cache de shaders sendo refeito. **Primeira compilação real de tudo o que entrou depois de `daa290cd`.** Janela 173 a 221 s: 28,3 FPS, 1.402 draws por quadro, 18,7 µs por draw; cauda com shaders compilando: acima de 40 ms 260 a 500 por minuto, `1% low` 4 a 6 FPS. `table entries (7.9.42)` 6,3 a 6,8 mil/s sem nulo; 4 programas com acesso global não rastreado (os da fase 2 de M17); `aspect is not depth` até 6.655/s; alvo de resolução dinâmica recriado até 57 vezes em 4 s. Relato do usuário: "quase boa", sombra escura que pisca com a câmera em movimento. Sem captura | `native-shader-gaps.md` S16.34 |
| `2026-11-12-noite-23e3908/` | `dev` `23e3908`, `Release` (o build da manhã: o da tarde falhou no MSVC) | Ocarina `171710`, `base`, parado na saída da cabana (das cinco partidas do Ocarina, todas na mesma configuração porque as políticas `nophi`, `nobarrier` e `noshader` não existiam nesse build, fica esta); Ocarina `171936`, `play`, sem estatísticas, com `perfil-cpu-20261112-171936_Main_play_23e3908_ocarina.json.gz` (o perfil de CPU dela, parado na saída da cabana, 13,9 s, PDB casado); Bananza `172143`, `base`, parado na caverna onde o save carrega; Pokopia `172427`, `base`, abrindo (a primeira partida dele guardada; **marco**: o Pokopia abre e roda a 60 FPS). Anexos: `anexo-bananza-caverna-23e3908.jpg` (o Bananza nessa vista, com o título da janela mostrando o commit; chão preto em volta da plataforma); `anexo-fritchii-v5.8.4-gpu-profile.txt.gz` e `anexo-fritchii-v5.8.4-no-mesh.txt.gz` (logs do Fritchii v5.8.4 na cabana do Ocarina, com `EDEN_NX2_GPU_PROFILE=1` e com `EDEN_NX2_NO_MESH=1`: a referência de C-R). **Passa de 1 MiB (1,2 MiB):** são quatro jogos e configurações, um perfil de CPU e os dois logs da referência | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" |
| `2026-11-12-bind-23e3908/` | `dev` `23e3908`, `Release` | Ocarina, perfil `bind` (`buffer_table_depth_on_color=bind`), andando: contadores de view nula por motivo em zero, recusas por chave | `native-shader-gaps.md` S13.49 |
| `2026-11-11-711-passo1-c572460/` | `dev` `c572460`, `Release` | Ocarina, `base`, `Conservative`, `accelerate_astc=Gpu`, mesmo roteiro (carga, ~15 s parado, ~15 s andando): `180404` com `Bc3` (rota de 7.11), `175552` com `Uncompressed`. `perfil-cpu-20261111-181030_…_ocarina.json.gz`: perfil de CPU de uma terceira partida do mesmo build, só andando, `Bc3` (14,7 s; o log dessa partida não foi enviado) | `gpu-contract-inventory.md` 7.11.15; perfil: `perf-ledger.md` 2, "Perfil de CPU só andando" |
| `2026-11-11-ocarina-s13c-42b3a6b/` | `dev` `42b3a6b`, `Release` | Ocarina, `211430` `base`: carga do save e ~90 s andando e girando a câmera na cabana inicial, com o S13c | `native-shader-gaps.md` S13.32; `gpu-contract-inventory.md` 7.5.45 |
| `2026-11-10-pai-alcance-8dc7044/` | `dev` `8dc7044` e pai `c95aa82`, `Release` | FE na praça: `091218` `dev` sem chave, `091337` pai, `091731` `dev` com `EDEN_NATIVE_SSBO_MARK_EXTENT=0`. Ocarina andando pela cena 3D: `092024` | `gpu-contract-inventory.md` 7.9.34 e 7.5.26; `ocarina-plan.md` O0.21 |

Do zip `vibeden-logs-20261110-084225` **ficaram de fora**, por serem repetição: as nove partidas do bisect de 2026-11-09
(`8728875` a `4eb1959`, `gpu-contract-inventory.md` 7.9.17) e a segunda partida do `45dca14` (sem CSV). Do zip
`vibeden-logs-20261110-092030`: a primeira partida de cada braço alternado (`090920` e `091047`), repetidas pelas guardadas.

**Limpeza de 2026-11-12** (planejador, pedido do usuário): conferidas as 18 pastas (34 partidas): nenhum arquivo
duplicado, nenhum `.gz` ilegível, todo log com `.info`, toda pasta com linha aqui e toda partida citada por um doc.
Saiu `2026-11-11-p8-db36b27/` (FE `060126`: partida de um build com defeito de diagnóstico, o hash do P8 no upload
acelerado, corrigido em seguida; a FE `062123` de `2026-11-11-p8-d0ae8a1/` a substitui; os números dela continuam em
`gpu-contract-inventory.md` 7.10.1 e o arquivo no histórico do git).

**Segunda limpeza de 2026-11-12** (pedido do usuário: sair o que perdeu o propósito, isto é, problema resolvido que
não é âncora nem marco). Saíram seis pastas; os arquivos continuam no histórico do git (último commit com elas:
`c070aad`; `git show c070aad:docs/logs/<pasta>/<arquivo>`), e as seções citadas guardam os números:

| Pasta que saiu | Por quê |
| --- | --- |
| `2026-11-09-revert79-45dca14` | braço "sem o 7.9" da tabela de custos do FE; a decisão do 7.9 está tomada e os números estão em `gpu-contract-inventory.md` 7.9.18 |
| `2026-11-10-janelas-90c3bae` | A/B das janelas do 7.9 no FE e no Ocarina; padrão confirmado pelo usuário em 2026-11-10, números em 7.9.30 |
| `2026-11-10-ocarina-s13b-fe5aea3` | rodada do S13b; substituída pela âncora provisória do Ocarina (`2026-11-11-ocarina-s13c-42b3a6b/`) |
| `2026-11-11-p0-gpuclock-e96dfaa` | P-0, `GPU Clocks` em `Normal`; o problema foi resolvido pelo P-1 (rodada `2026-11-11-p1-clock-2258780/`), números em 7.10.32 |
| `2026-11-11-710-passo1-50bbb39` | passo 1 de 7.10 no Ocarina; substituída pela do passo 2 (`2026-11-11-710-passo2-4ef53cd/`), números em 7.10.15 |
| `2026-11-11-p8-d0ae8a1` | rodada do diagnóstico P8 que localizou as recriações; os passos 1 e 2 de 7.10 saíram dela, números em 7.10.3 |

**Ficaram, e por quê:** `2026-11-10-pai-alcance-8dc7044/` (tem a partida da **âncora** do FE, `c95aa82`);
`2026-11-11-fe-ab-42b3a6b/` (último saldo do FE); `2026-11-11-ocarina-s13c-42b3a6b/` (âncora provisória do Ocarina);
`2026-11-12-saida-cabana-23e3908/` (ponto de medida atual do Ocarina, com o perfil de CPU); `2026-11-11-p1-clock-2258780/`
(padrão novo com A/B devido antes do `main`); `2026-11-11-710-keep-e96dfaa/` (os dois braços da mitigação
`contained_images`, em vigor); `2026-11-11-710-passo2-4ef53cd/` e `2026-11-11-711-passo1-c572460/` (7.10 e 7.11
abertos; a primeira tem o perfil de CPU); `2026-11-11-passo3-f2c2daf/` (7.5 passo 3, triagem pendente); as duas de
2026-11-12 dos shaders (itens em curso).



## Estado do verificador

| Item | Estado | Quem age | Fonte |
| --- | --- | --- | --- |
| logs_index.py | `encerrado`; Logs-B1/B2/B3 fechados; Logs-D1 incorporada; acervo real verificado no relato | ninguém | Logs.7 |

### Logs.2 Logs-B1 e Logs-B2: fechamento (planejador, 2026-11-14; sobre `fc573c7`)

**Decisão:** Logs-B1 e Logs-B2 incorporados com os critérios "fecha quando" de Logs.1, sem contestação. Entram agora
porque são os únicos [B] abertos de ferramenta além de S16-B2 e o `main` espera o `dev` sem item bloqueado pela metade.

- **Logs-B1:** em `frame_numbers`, só o cabeçalho (primeira linha não numérica antes de qualquer dado) e as linhas que o
  formato do CSV de quadros declara como não-dado são puladas; uma linha de dado ilegível depois disso é **problema** no
  `--check` e a partida não publica números de quadro no índice (aparece como CSV quebrado, não com números parciais).
  O codador confere no escritor do CSV (`frame_stats_session.cpp`) o que é cabeçalho e o que pode vir antes do primeiro
  quadro, e diz no relato.
- **Logs-B2:** todo `.gz` sob `docs/logs/` que não seja anexo nem perfil é testado como gzip legível; ilegível é
  problema, qualquer que seja o nome. Arquivo com nome fora do padrão `RUN` vira aviso nomeado (hoje some sem
  diagnóstico); anexos e perfis válidos continuam aceitos.
- **Logs-D1, incorporada:** `.info` vazio ou sem commit vira aviso que diz que o commit veio do nome do arquivo.
  Barata e do mesmo tipo de falha (5.1).
- **Testes:** os casos que Logs.1 pede (CSV legível, CSV ausente como aviso, corrupção depois de um intervalo válido,
  gzip reconhecido ilegível, nome inesperado, `.info` vazio), num teste junto da ferramenta; cada mutação que volta a
  pular em silêncio derruba asserção. `--check` sobre o `docs/logs/` real sem `PROBLEM` novo (se aparecer um, é dado
  real quebrado: pare e reporte, não apague).

### Logs.6 Relato: Logs-B1 por formato e Logs-B3 (codador, 2026-11-14; `a90c74c..57c2e52`)

`57c2e52`, em `tools/logs-index/logs_index.py` e `test_logs_index.py`.

- **Logs-B1:** a validação deixou de ser `float()`. Cada campo tem de casar com `^[0-9]+\.[0-9]{3}$` (`MsText`, `%llu.%03llu`
  em `video_core/frame_stats.h`): o timestamp de toda linha de dado, inclusive a primeira, e o frametime de toda linha
  menos a primeira, que tem de ser vazio. `NaN`, `inf`, `1e1`, sinais, número sem três casas e vazio fora da primeira
  linha caem sem lista de exceções. Espaço nas pontas continua tolerado (`strip()`, para o CRLF).
- **Logs-B3:** todo `<partida>.frametimes*.csv` é validado; o quebrado vira `PROBLEM: broken frame CSV: <pasta>/<arquivo>`
  e a partida não publica números de quadro. Com todos válidos, os números vêm do maior, como antes.
- **Testes:** `test_logs_index.py` 14 casos (10 + 4): frametime com `NaN`, `inf`, `-inf`, `1e1`, `-16.667`, `16.6`,
  `+16.667` e vazio; timestamp com `NaN`, `inf`, `1e1`, `-33.334` e `33`; `NaN` e `inf` no timestamp da primeira linha de
  dado; segundo CSV menor quebrado com o primeiro válido (nomeado); controle com dois CSVs válidos (números do maior).
  **Mutações** (2 de 2 derrubadas por asserção; controle 0): voltar ao `float()` derruba 15 subcasos; validar só o maior
  CSV derruba o do segundo CSV quebrado.
- **`--check` no `docs/logs/` real, com a regra nova:** `0 problem(s), 9 warning(s)`, os mesmos de antes; `INDEX.md` sem
  diferença. Nenhum CSV real acusou (o "Pare se" não disparou); nenhum log tocado.
- **Não rodou:** `msvc-check` (só Python); nada no emulador. **Lacunas locais:** nenhuma.

### Logs.7 Parecer do delta de Logs-B1/B3 sobre `e2bfa6d` (revisor, 2026-11-14)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. Logs-B1 e Logs-B3 fechados; Logs-B2 e Logs-D1 mantêm o
resultado de Logs.4. Caixa 33, faixa `a90c74c..12632a8`, código e testes em `57c2e52`.

- **Logs-B1 (verificado):** `frame_numbers` valida os campos pelo padrão decimal de três casas antes da conversão.
  Conferido contra `MsText` (`frame_stats.h:766`, `%llu.%03llu`) e `CsvText::Next`: o timestamp é numérico em todo
  dado; só o primeiro frametime é vazio. A expressão condicional exige vazio na primeira linha e o padrão nas
  seguintes. `NaN`, `inf`, sinais, expoente e casas fora do formato são recusados, inclusive no primeiro timestamp.
  O erro retorna sem números; `collect` o transforma em problema e `main --check` retorna 1. Isso fecha as sondas
  de não finitos de Logs.4 sem depender da permissividade de `float()`.
- **Logs-B3 (verificado):** `collect` percorre todos os CSVs associados, inclusive os menores, e nomeia cada arquivo
  quebrado no problema. A marca `csv_error` persiste durante todo o laço; após ele, qualquer erro força `frames=None`,
  mesmo que o maior CSV válido tenha sido lido antes ou depois. `write_index` publica traços, sem métricas parciais.
  Quando todos são válidos, só o maior fornece os números, como a regra anterior; não houve mudança de agregação.
- **Testes e relato (verificado por leitura):** 14 casos, com subcasos de campos inválidos nas duas colunas,
  primeiro timestamp não finito, segundo CSV menor quebrado nomeado e controle com dois CSVs válidos. As duas
  mutações relatadas em Logs.6 distinguem os reparos (15 subcasos para a conversão permissiva e um caso para a
  validação só do maior). O check do acervo real foi executado pelo codador e pelo planejador: 0 problemas/9 avisos,
  índice sem diferença, coerente com o formato observado e sem acionamento do “Pare se”.
- **Limites preservados:** não valida coerência entre timestamp e duração, não agrega sessões, não estende o pedido
  a CSV órfão; são os limites explícitos de Logs.5. Não altera dados, comportamento do emulador, retenção ou leitura
  do `perf-report`. A correção permanece no verificador existente, sem mecanismo paralelo nem custo por draw.
- **Fora do diff:** nenhum achado novo. Este aceite encerra a ferramenta revisada, não transforma o índice em prova
  de comparabilidade das rodadas e não substitui os gates independentes de produto.

**Rodou:** só leitura do delta, do escritor real, dos consumidores, testes e relatos; `git diff --check` limpo.
**Não rodou:** 14 casos, duas mutações, `--check` do acervo e verificador do índice de código já relatados, sem
inconsistência ou suspeita nova que justifique repetição. Sem MSVC, GPU ou jogo (só Python tocado). Nenhum código
ou `INDEX.md` real alterado pelo revisor. Próximos ids: Logs-B4/D2.

**Terceira limpeza, de 2026-11-23** (pedido do usuário: arquivar o que está ultrapassado). Critério: "sem propósito"
da tabela do topo. Os arquivos continuam no histórico do git (último commit com elas: `014e5c0`;
`git show 014e5c0:docs/logs/<pasta>/<arquivo>`), e as seções citadas guardam os números:

| Pasta que saiu | Por quê |
| --- | --- |
| `2026-11-14-dp0-73a8ed9` | rodada da simulação de DP0; item encerrado, números em `draw-path-plan.md` 7.3 (registro) |
| `2026-11-14-gpu-lists-cut-614ff48` | regressão da etapa 1 das command lists; resolvida (`cut` é padrão com a imagem certa), números em `gpu-produced-data-plan.md` 15.22 |
| `2026-11-15-gpu-lists-delta-49fb2da` | delta das command lists; resolvido, números em `gpu-produced-data-plan.md` 15.33 |
| `2026-11-15-gpu-lists-ocarina-e2787ab` | aceite do delta, segunda parte; resolvido, números em `gpu-produced-data-plan.md` 15.34 |
| `2026-11-15-gpu-lists-retire-ec3c7e3` | Ocarina com a retirada (manchas brancas); resolvido, números em `gpu-produced-data-plan.md` 15.42 |
| `2026-11-15-gpu-lists-cmd-430c392` | `cut` com `EDEN_LIST_DIAG=cmd` (manchas brancas); resolvido, números no quadro de `gpu-produced-data-plan.md` |
| `2026-11-15-stats-probes-e2787ab` | custo do nível 1 das estatísticas; medido e encerrado, números em `speed-round.md` V10.9 |
| `2026-11-15-perfis-dbbc07c` | perfis que mostraram a trava de `OnCPUWrite`; resolvido pelo E2a (`mirror` padrão); nenhum doc vivo citava |
| `2026-11-16-tetos-8ed8b12` | tetos de 16/11; refeitos em `2026-11-22-etapa0-99a68c0/`, números em `draw-path-plan.md` 19 (registro) |
| `2026-11-16-paralelo-f49ab9a` | PD-1b (`parado`) e custo do `cut`; números em `draw-path-plan.md` 26.2 e `gpu-produced-data-plan.md` 15.57 |
| `2026-11-16-lw1-95b4c41` | LW-1; substituída por `2026-11-17-estavel-f38d135/` e `2026-11-17-auto-c3a-c2502df/`, números em `gpu-produced-data-plan.md` 15.61 |
| `2026-11-17-auto-69cb66f` | `gpu_list_reads=auto` que media errado; substituída por `2026-11-17-auto-c3a-c2502df/`, números em `gpu-produced-data-plan.md` 15.62 |
| `2026-11-18-e1-9ebcd7b` | portão da E1 (`buffer_commands=staged`); encerrado, números em `draw-path-plan.md` 29.2 (registro) |
| `2026-11-22-xp-3dd3927` | `posted` e `direct`, experimentos `retirado`; leitura em `draw-path-plan.md` 32.146 (registro) |
| `2026-11-23-sl-db835a3` | travamentos da primeira rodada SL; corrigidos (32.155), leitura em `draw-path-plan.md` 32.154 (registro) |
| `2026-11-11-710-keep-e96dfaa` | `contained_images` `keep` contra `discard`; decidido (`discard` padrão), números em `gpu-contract-inventory.md` 7.10.30 (registro) e `findings.md` |
| `2026-11-11-710-passo2-4ef53cd` | passo 2 de 7.10, `Bc3` contra `Uncompressed`, e o perfil de CPU dele; números em 7.10.22 (registro) e `findings.md` |
| `2026-11-12-saida-cabana-23e3908` | parado na saída da cabana e o perfil de CPU de 12/11; a análise foi ao registro de `perf-ledger.md`; perfis mais novos em `2026-11-21-ab-semana-824fb44/` e `2026-11-22-blocos1-4-99a68c0/` |
| `2026-11-12-porta-0edacc7` | porta da cabana com B2b e B3 e o braço `noshader`; resolvido, leitura em `native-shader-gaps.md` S15.47 (registro) |
| `2026-11-12-s13d-shaders-d89f3c5` | forma A e as 22 recusas do Bananza; resolvidas, leitura no registro de `native-shader-gaps.md` |
| `2026-11-13-b4-c5ab548` | B4 passos 5 a 8 (pipeline de mesh zero); entregue, leitura em `native-shader-gaps.md` S15.58 (registro) |
| `2026-11-13-bisseccao-a95602c` | bissecção das cunhas do mesh; causa achada (`findings.md`), S15.71 (registro) |
| `2026-11-13-branch-1c0ce82` | primeira compilação da reestruturação do lowering na branch; integrada, S16.25 (registro) |
| `2026-11-13-cunha-fora-2a4a2cf` | captura da cunha do mesh na varanda; resolvida, S15.67 (registro) |
| `2026-11-13-feixes-fc713ed` | primeiros draws de mesh com feixes brancos; resolvido, S15.64 (registro) |
| `2026-11-13-fritchii-undef-zero` | captura do Fritchii que retirou o `OpUndef` como causa das cunhas; S15.71 (registro) |
| `2026-11-13-janela-zero-6f846c6` | captura com as janelas de storage em zero; as cunhas não vinham delas, registro de `native-shader-gaps.md` |
| `2026-11-13-mesh-dump-34b0d3c` | partida com dump do mesh; resolvido, S15.66 (registro) |
| `2026-11-13-noite-e05e3f1` | cabana com e sem cache de shaders (cunhas); resolvido, S15.72 e S15.73 (registro) |
| `2026-11-14-carga-d1930fc` | Ocarina que não passava da carga do save com a fase 2 de M17; resolvido, `gpu-contract-inventory.md` 7.9.57 e 7.9.58 |
| `2026-11-14-speed-cf460d1` | primeira rodada da branch `speed`; integrada ao `dev`, leitura em `speed-round.md` W.1 (registro) |
| `2026-11-15-desempenho-1779840` | rodada de E2a, MD, GW e da sonda UM-0; itens entregues ou encerrados, números em `draw-path-plan.md` 15 (registro) e `unified-memory-plan.md` 4.1 (registro) |
