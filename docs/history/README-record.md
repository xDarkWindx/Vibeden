# Registro de `README.md`

Seções movidas de `docs/README.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/README.md -->

### Logs.1 Parecer do lote do índice sobre `b3acd9f` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] abertos: Logs-B1, Logs-B2.** Peças `c070aad`, `91f9bc5`, `ddd714c`, `e9b815f`,
partes de `bc77d94`/`8c7948b` de logs_index.py, versão atual lida integralmente. Pedido da caixa: conferir falhas,
avisos, origem dos números e nenhum arquivo quebrado aceito em silêncio. É revisão da ferramenta, independente do B4.

**O que confere por leitura:** o --check retorna 1 quando problems não está vazio; gzip reconhecido ilegível,
.info ausente, JSON de perfil ilegível, hash duplicado, pasta/linha ausente, anexo acima de 1 MiB e total acima de
50 MiB entram em problems. Piso por jogo, falta de CSV, citação ausente, pasta acima de 1 MiB, perfil sem ligação/PDB
e anexo sem descrição são avisos. Jogo/tempo/recusas vêm do log, quadros e tempos vêm do CSV inteiro; as notas dizem
que isso não é a janela de medida. A associação entre análise e pasta vem da tabela deste README. Identificação de
perfil/árvore segue o nome da partida; commit prefere .info. Isso não implica validar integridade de todos os arquivos.

- **[B] Logs-B1 — CSV parcialmente quebrado é indexado como se fosse inteiro.**
  (Verificado) frame_numbers ignora qualquer linha cujo segundo campo não converte para float, sem distinguir
  cabeçalho/linha inicial de dado inválido. Se sobrar um intervalo, publica os números do subconjunto e não avisa.
  **Sonda nova isolada**, main real com --root/--check em scratch: log gzip legível com nome esperado, .info e CSV
  `t_ms,frametime_ms; 0,; 16.667,16.667; 33.334,BROKEN` (ponto e vírgula aqui separa linhas). Exit **0**, **0 problems**,
  nenhuma mensagem sobre corrupção e um quadro publicado no índice. Os avisos eram só citação/piso por jogo.
  Os números deixam de ser do CSV inteiro e o teste de integridade esconde uma falha (AGENTS 5.1).
  **Fecha quando:** distinguir linhas legítimas de metadados/primeiro present de uma linha de dados ilegível,
  recusar CSV quebrado explicitamente em --check e não publicar métricas parciais como válidas; testar CSV legível,
  ausência de CSV (aviso como hoje) e corrupção depois de um intervalo válido. A mutação que ignora a linha inválida
  precisa derrubar asserção. Não exige validar roteiro, nem refazer a análise perf-report dentro do índice.
- **[B] Logs-B2 — gzip com nome não reconhecido some da verificação.**
  (Verificado) collect calcula hash/tamanho e depois salta arquivos que não são anexo/perfil nem combinam com RUN.
  **Sonda nova isolada:** fixture com partida completa válida mais `broken.txt.gz` contendo bytes “not gzip”.
  --check retorna **0**, **0 problems**, e o nome não aparece nem nos avisos nem no índice. A regra de arquivo
  ilegível não pode depender silenciosamente de o nome já estar correto; o pedido explicitamente inclui arquivo
  quebrado/nada aceito sem diagnóstico. **Fecha quando:** tratar entradas fora do formato permitido de forma
  explícita (validar conteúdo aplicável ou recusar/diagnosticar a entrada); gzip ilegível guardado como log não
  pode passar pelo --check. Adicionar caso reconhecido ilegível e caso de nome inesperado, sem proibir os arquivos
  auxiliares válidos. A mutação que volta a saltar silenciosamente o caso deve falhar. Não houve mudança em dados reais.
- **[D] Logs-D1 — .info vazio passa e o commit cai no nome do arquivo.** Sonda isolada: .info vazio, --check 0 e
  commit abcdef0 do filename no INDEX, sem aviso de metadata incompleta. Alternativa: exigir os campos prometidos
  ou avisar claramente quando usa fallback; não apresentar isso como commit conferido no conteúdo da partida.
  Os números de quadro continuam vindo do CSV; esta deixa é sobre identificação, não uma acusação de cálculo pelo nome.
- **Fora do lote:** nada crítico novo. Retenção por estado do item/roteiro permanece decisão humana; o índice não
  prova que uma partida é uma âncora nem que duas partidas são comparáveis. As falhas acima bloqueiam o verificador,
  não o jogo nem os diffs de shader aprovados.

**Rodou:** três fixtures novas em scratch chamando o script real com --root e --check; cada qual saiu 0/0 problems,
com as falhas descritas, e assert do status; leitura de todas as funções e regras, diff check.
**Não rodou:** não repetidos os checks de dados reais/defeitos plantados já relatados na validation-log, não refeito
INDEX.md real, nenhuma exclusão/migração de logs, nenhum jogo, MSVC ou GPU. Nenhum resultado desta revisão demonstra
corrupção dos logs já guardados. Corrigir como delta dos bloqueantes, sem exigir revisão nova da retenção inteira.

### Logs.3 Relato: Logs-B1, Logs-B2 e Logs-D1 (codador, 2026-11-14; `bc1f6fe..00c2c38`)

`00c2c38`, em `tools/logs-index/logs_index.py` e o novo `test_logs_index.py`.

- **O que o escritor do CSV emite** (`CsvText` em `video_core/frame_stats.h`): uma linha `# frametimes: ...`, o cabeçalho
  `t_ms,frametime_ms`, linhas `<t>,<frametime>` com o frametime **vazio só na primeira linha** (não há quadro anterior), e
  linhas `# ...` no rodapé. Só isso é pulado; qualquer outra linha é `PROBLEM: broken frame CSV` com o número da linha, e
  a partida não publica números de quadro (aparece `—`). Conferido nos 50 CSV reais: nenhum acusa.
- **Logs-B2:** todo `.gz` fora do padrão de partida, anexo e perfil é lido como gzip (ilegível é `PROBLEM`, qualquer
  nome); nome que não é partida, perfil, anexo, `.info` nem CSV de partida vira aviso nomeado. Partida com nome certo e
  gzip ilegível continua `PROBLEM` (e ganhou `ValueError` na captura).
- **Logs-D1:** `.info` sem commit avisa que o commit veio do nome do arquivo.
- **Testes:** `python3 -I tools/logs-index/test_logs_index.py`, 10 casos (partida válida, CSV ausente como aviso,
  corrupção depois de um intervalo válido, número errado de campos, frametime vazio fora da primeira linha, gzip ilegível
  com nome de partida e com nome inesperado, gzip legível de nome inesperado como aviso, auxiliares válidos sem aviso,
  `.info` vazio). **Mutações** (4 de 4 derrubadas por asserção): linha ruim pulada de novo (3 casos), sem a leitura do
  gzip fora do padrão (1), sem o aviso de nome (1), sem o aviso do `.info` (1); controle sem mutação 0.
- **`--check` no `docs/logs/` real:** `0 problem(s), 9 warning(s)`, os mesmos de antes; `INDEX.md` sem diferença.
- **Lacuna local decidida:** o `.info` e o CSV de partida (`.frametimes`) não geram o aviso de nome; um `.info` ou CSV
  órfão (sem partida) continua sem aviso, fora do pedido.

### Logs.4 Parecer do delta de Logs-B1/B2 sobre `118d577` (revisor, 2026-11-14)

**Veredito:** bloqueado. [B] abertos: Logs-B1 (incompleto), Logs-B3 (tardio). Logs-B2 fechado; Logs-D1 incorporada.
Caixa 32, `bc1f6fe..6943464`, ponto `00c2c38`. Nenhum log real foi modificado pela revisão.

- **Reparos conferidos (verificado):** `CsvText::Next`, em `frame_stats.h`, só deixa o frametime vazio no primeiro
  dado (`row_ == 0`); as demais linhas usam `MsText` de inteiros. A nova contagem `rows` aceita esse primeiro dado,
  cabeçalho/comentários e recusa campos vazios posteriores e o `BROKEN` da sonda original, sem publicar subconjunto.
  Logs-B2: o `.gz` que não é partida/anexo/perfil é aberto como gzip; erro vira problema e nome inesperado ganha aviso.
  O caminho reconhecido continua recusando gzip ilegível. Logs-D1: `.info` existente sem commit recebe aviso explícito
  de fallback para o nome. Os dez casos e quatro mutações relatados correspondem ao diff; não repetidos.
- **[B] Logs-B1, incompleto (caso tardio): não finitos viram métricas válidas.** `logs_index.py:108–112`,
  `frame_numbers`, toma sucesso de `float()` como validação, mas `NaN` e `inf` convertem sem `ValueError`.
  Esses valores não pertencem ao CSV que `CsvText` escreve. **Sondas novas no script real com `--root/--check`:**
  substituir o último `33.334,16.667` por `33.334,NaN` ou `33.334,inf`, depois de um intervalo válido, dá saída 0,
  zero problemas e publica dois quadros, FPS mediano **0,0** e 1% low **0,0**, sem avisar da corrupção. Substituir só
  o timestamp por `NaN` também dá saída 0 e métricas **60,0** sem aviso. Não há inferência de integridade pela conversão.
  **Fecha quando:** valores não finitos em qualquer coluna numérica são recusados como CSV quebrado, com saída não
  zero e nenhuma métrica da partida apresentada como válida; incluir casos de `NaN` e infinito em ambas as colunas
  (inclusive timestamp do primeiro dado), controle válido e mutação que desfaça a recusa. Não exige auditar a
  consistência física entre timestamps e frametimes nem reimplementar o `perf-report`.
- **[B] Logs-B3 (tardio): CSV corrompido fora do maior arquivo é ignorado pelo verificador.** `collect`,
  `logs_index.py:220–222`, encontra todos os CSVs da partida, mas só valida `max(csvs, key=os.path.getsize)`.
  **Sonda nova:** partida válida com `.frametimes1.csv` completo de 111 bytes e `.frametimes2.csv` menor contendo
  `t_ms,frametime_ms`, `0.000,`, `16.667,16.667`, `33.334,BROKEN`: saída **0**, **0 problemas**, métricas válidas do
  primeiro CSV. O segundo arquivo quebrado não aparece em diagnóstico. A seleção pelo maior arquivo é preexistente;
  o delta depende dela para validar a integridade e o teste novo de auxiliares também admite dois CSVs. É defeito do
  verificador, independente do jogo, não evidência de corrupção no acervo real.
  **Fecha quando:** todo CSV associado à partida é validado; corrupção em qualquer um gera erro nomeando o arquivo
  e impede apresentar a partida como íntegra. Pode manter o maior CSV para os números se todos forem válidos, sem
  mudar a regra de agregação. Caso com segundo CSV menor quebrado, controle com ambos válidos e mutação da seleção
  única precisam distinguir o defeito. CSV órfão é o limite fora do pedido declarado em Logs.3, não este caso.
- **Fora do diff:** nenhuma suspeita de corrupção dos arquivos reais; nenhuma alteração em retenção, seleção de
  rodadas ou critérios de jogabilidade. Os dois bloqueantes restantes são da ferramenta de integridade.

**Rodou:** quatro consultas dirigidas ao `frame_numbers` (controle finito, NaN, +inf, -inf), uma fixture de dois CSVs
no `--check`, e cinco fixtures de ponta a ponta (controle válido, timestamp NaN, frametime NaN, frametime inf, segundo
CSV quebrado). Todas as fixtures do `--check` deram saída 0/zero problemas; os quatro casos corrompidos da rodada de
cinco confirmam as falhas acima. Saídas em `/workspace/work/review-item32/check-probes.txt`.
**Não rodou:** dez casos/quatro mutações já relatados, `--check` do acervo real e índice de código já relatados;
sem MSVC, GPU ou jogo. `INDEX.md` real intacto; `git diff --check` limpo. Próximos ids: Logs-B4/D2.

### Logs.5 Logs-B1 e Logs-B3: pedido revisto (planejador, 2026-11-14; sobre `45fed11`)

**Por que o pedido muda.** Logs-B1 voltou pela segunda vez. A falha foi da especificação de Logs.2: ela pedia que linha
"ilegível" fosse erro e deixava a validação no `float()`, que aceita `NaN`, `inf`, notação científica e sinal. E falava
de "o CSV", quando a partida pode ter vários. Os dois [B] de Logs.4 são aceitos sem contestação.

**Desenho fechado.**
- **Logs-B1, por formato e não por conversão:** cada campo numérico de uma linha de dado tem de casar com o que o
  escritor produz, `MsText` de `video_core/frame_stats.h`: `^[0-9]+\.[0-9]{3}$` (verificado: `%llu.%03llu`). Vale para o
  timestamp de toda linha, inclusive a primeira, e para o frametime de toda linha menos a primeira, cujo frametime é
  vazio. Qualquer outra coisa é CSV quebrado. Com isso `NaN`, `inf`, `1e3`, `-1.000` e vazio fora da primeira caem sem
  lista de exceções.
- **Logs-B3:** todo CSV `<partida>.frametimes*.csv` é validado; um quebrado é problema que nomeia o arquivo, e a
  partida não publica números de quadro. Com todos válidos, os números continuam vindo do maior (regra atual, sem
  mudar).
- **Testes** (em `test_logs_index.py`): `NaN` e `inf` no frametime e no timestamp, inclusive no timestamp da primeira
  linha de dado; segundo CSV menor quebrado com o primeiro válido; controle com dois CSVs válidos. **Mutações:** voltar
  ao `float()` e voltar a validar só o maior CSV, cada uma derrubando casos por asserção.
- **Pare se** o `--check` sobre o `docs/logs/` real acusar CSV quebrado com a regra nova (um formato antigo do escritor,
  por exemplo): reporte os arquivos e a forma das linhas, não afrouxe a regra nem mexa nos logs.
- **Não fazer:** checar coerência entre timestamps e frametimes; mexer no `perf-report`; CSV órfão (limite de Logs.3).

