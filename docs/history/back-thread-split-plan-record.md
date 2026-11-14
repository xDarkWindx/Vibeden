# Registro de `back-thread-split-plan.md`

Seções movidas de `docs/back-thread-split-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/back-thread-split-plan.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### 3.16 Revisão do PokeDinner (2026-11-04)

`git.eden-emu.dev` é bloqueado pela rede da sessão; lido o espelho `github.com/969981/PokeDinner-a-Eglantine-Fork`
(snapshot do master do Forgejo `216b5034c60a`, 3 de novembro), comparado com o espelho `pokedinner` deste
repositório (2 de novembro): ~13,5 mil linhas em 211 arquivos (boa parte de mesh shaders, upscale temporal,
memória esparsa do Switch 2, áudio). O que toca nosso gargalo:

| Mudança | O que faz | Situação aqui |
| --- | --- | --- |
| Upload inline adiado (`EDEN_NX2_INLINE_DEFER`, ligado lá) | Upload inline sem dados da GPU na região só escreve a memória e acumula a invalidação para o próximo `FlushCaching` ("milhares de escritas inline entre draws, ~10% da thread da GPU" no título deles) | Portado atrás de `EDEN_INLINE_DEFER=1` (desligado). Mesmo contrato das escritas de constant buffer: todos os consumidores chamam `FlushCaching` antes (draw, clear, compute, condicional, DMA, 2D, iguais nas duas bases); o acumulado é por canal |
| `ShaderCache::InvalidateRegions` | `InnerInvalidation` invalida o shader cache com um lock e uma passada de remoção para todas as regiões | Portado (mesma semântica, com o `DropRejections` que a nossa versão tem) |
| `RemovePendingShaders` com busca binária acima de 16 | Menos custo quando muitos shaders são removidos | Não portado (raro em regime) |
| `EDEN_NX2_FRAMES_AHEAD` (pacing) | Na apresentação do vi2 deles o jogo espera a fence do frame atual; com o modo ligado espera a do anterior (o jogo prepara N+1 enquanto a GPU emulada faz N), voltando a esperar o atual se a GPU estiver atrás | Não se transporta: nossa apresentação é o `BufferQueue` do nvnflinger (até 2 pendentes, sem espera direta). A pista vale: descobrir **o que o jogo espera** nos ~5-6 ms por frame em que a GPU emulada fica parada |
| `GpuSplit::WaitForWriters` | Espera parcial do split: só até o último compute/cópia enviado, para ler command lists escritas pela GPU | Não se aplica aos acquires (a leitura do semáforo usa o rasterizador, que precisa da thread de trás parada) |
| Upscale temporal (`AccelerateTemporalUpscale`) | Substituto do DLSS do Switch 2 via Fermi2D | Fora do escopo; pode importar quando a GPU real virar o limite perto de 30 FPS |

### 3.18 Revisão de correção do branch (2026-11-04)

Revisão do diff `origin/main...perf/back-thread-split`, apontamentos conferidos no código:

| Apontamento | Correção |
| --- | --- |
| `EDEN_INLINE_DEFER` adiava também a invalidação do cache de texturas; uma leitura da CPU que baixa uma imagem escrita pela GPU (`FlushRegion`), o `DrawTexture` (sem `FlushCaching`) ou o present podiam ver/devolver a imagem velha | Modo `1` agora adia só buffer e shader (seguro: a faixa não tem dados da GPU para baixar, e todo bind e busca de pipeline vem depois de um `FlushCaching`); o comportamento do PokeDinner ficou no modo `2`, com o risco documentado. `DrawTexture` passou a chamar `FlushCaching` como os outros draws |
| `EDEN_CPU_WRITE_PAGES`: uma página lembrada nunca saía da lista | As páginas lembradas valem só até as escritas seguradas do núcleo serem aplicadas (`GPUDirtyMemoryManager::Gather`, a cada command list ou fence: uma época por núcleo); depois são consultadas de novo |
| (achado ao conferir) A leitura da CPU que baixa dados da GPU sobre a memória do guest (`gpu.cpp`, `GetFlushArea` → `FlushRegion`) não aplicava antes as escritas seguradas: o download podia sobrescrevê-las. Já existia antes deste branch | `InvalidateGPUCache()` antes do `FlushRegion`, como o PokeDinner faz; o lambda copia a área em vez de referenciá-la |
| `EDEN_FLUSH_DRAWS` dava período de N+32 (160 para 128) | Arredonda N para múltiplo de 32 e submete a cada N−1 draws; sem a variável, o comportamento é o de antes |
| `is_draw_thread` ficava ligado na frente se ela preparou draws antes do split começar (estatística errada e corrida ao ler o `chunk` do scheduler) | Zerado na frente quando o split começa |
| Carimbos de "acordar" deixados por uma espera que não dormiu eram usados pela próxima | Zerados antes de cada tentativa de dormir |
| "front slept per drain" contava também as esperas por espaço no ring | Conta só as do `Drain` |
| `acquire_changed` comparava a leitura crua com uma que pode vir de um readback de buffer da GPU; operações desconhecidas contavam como máscara | Compara com outra leitura crua; só as três operações conhecidas são contadas |
| Saídas antes de pegar o lock caíam em `unlock` | Caem em `tail` |
| Tabela de downloads repetida por especialização do `ConfigureImpl` | Uma só, numa função fora do template |
| `Begin()` sem uso | Removido |

Também conferido: a invalidação do shader cache em lote equivale à por região (uma entrada marcada sai do
`invalidation_cache` na hora e `RemovePendingShaders` remove duplicatas); `StatsQueued` pega só o
`queue_mutex`, sem ordem nova de locks; as anotações de release lidas pela frente só depois de um `Drain` (thread de
trás parada, `consumed` com release/acquire).

### 3.24 Parecer do reinício das estatísticas por partida (revisor, 2026-11-14; `9fb206d`)

**Veredito:** o reparo de Smell-D19 fica `bloqueado` por **Stats-B1 (tardio)**. Achado da revisão estrutural
`history/reviewer-structure-2026-11-14.md`, G11. Não é bloqueante novo do `[Health]`, FrameStats ou da execução do jogo.

- **[B] Stats-B1: contadores da partida anterior entram nas taxas da próxima.** (Verificado)
  `back_thread_stats.cpp:59-72`, `Shared shared` é global; `BeginSession` reinicia `window_time`, `window_stamp` e
  `draw_thread`, mas não os contadores de intervalo de `shared`. O primeiro `Report` (78–82) também não os limpa;
  o próximo faz `Take`/`exchange(0)` e divide pelo tempo **da partida nova** (`Report`, por exemplo 165–172 para fences).
  Entre o último report da partida A e seu shutdown podem ficar 400 fences e 800 reports de amostras. Após
  `BeginSession` de B os dois ainda estão lá; sem fence nova, uma janela de quatro segundos pode dizer 100 fences/s.
  O pedido de Smell-D19 era que a segunda partida fosse a mesma medida da primeira, não só reiniciar o denominador
  (`history/code-smells-2026-11-12.md`, decisões do planejador). Origem da mudança: `2171939`; por isso o achado é tardio.
- **Fecha quando:** cada contador usado como delta/taxa de um intervalo pertence só à sessão e janela que o denominador
  descreve. Totais explicitamente do processo devem conservar essa semântica separada; não basta zerar tudo sem
  distinguir contadores que outro consumidor usa por diferença. Cobrir duas partidas no mesmo processo, resíduo no
  fim da primeira, zero atividade na segunda e atividade nova conhecida; conferir que o primeiro report da segunda
  não herda nada e que a fronteira da primeira janela não mistura intervalos. Uma mutação que retire o reinício ou a
  base de delta deve falhar. Não exige partida nova no Windows para demonstrar a aritmética do reparo.
- **Prioridade/alcance:** bloqueia o aceite do reparo de estatísticas e o uso desses primeiros intervalos como evidência
  entre partidas; não afirma que medidas feitas em processos separados estejam contaminadas. Não altera os gates de
  custo/jogo existentes nem pede refazer todos os logs. Para log com múltiplas partidas, não usar o primeiro intervalo
  da seguinte como evidência até o reparo ou até excluir sua contaminação.

**Rodou:** corpo real de `BeginSession` extraído sem alteração, tipos reais e globais mínimos em C++20/O2: draws zera,
fences 400 e samples 800 persistem; controle limpo dá zero. **Não rodou:** `Report` completo, suítes já relatadas,
emulador, MSVC ou jogo. Sonda e limites em `history/reviewer-structure-2026-11-14.md` 4.2. Próximos ids: Stats-B2/D1.

### 3.28 Parecer do delta de Stats-B1 sobre `d1930fc` (revisor, 2026-11-14)

**Veredito:** `aprovado`. **Stats-B1 fechado; [B] abertos nesta peça: nenhum.** Caixa 27, diff
`8d3ebc1..55f3c98`, fechamento 3.25, relato 3.26 e decisão do desvio em 3.27.

- **Fidelidade (verificado por leitura):** o primeiro `Report()` executa o mesmo corpo com emissão desligada e
  divisores válidos, depois abre a janela e limpa o registro da thread de draw. `LOG_INFO` local avalia os argumentos
  também no descarte; os `Take`, MeshStats e bases de diferença não ficaram numa segunda lista que possa divergir.
  No relatório normal os trechos de cálculo, linhas e ordem foram preservados pelo diff. O macro é restaurado ao fim
  da função e o caminho com stats desligadas conserva o gate de `MaybeReport`.
- **Desvio do desenho aceito:** avançar `image_upload_interval` é necessário para invalidar os registros do intervalo
  anterior. É uma geração, não um total de eventos a preservar; manter o id deixaria a imagem mais reenviada da
  partida anterior válida. A escrita ocorre no dono que já a fazia; o caso/mutação `drain-keeps-interval` conferem o
  efeito. O reset da tabela de repetições e o avanço de DirtyGuardReader/ListDiag também pertencem ao corte do
  intervalo; totais usados pelo puller por diferença e `shared.frame` não são zerados.
- **Evidência conferida, não repetida:** o harness inclui o `.cpp` real e captura `FmtLogMessageImpl`, envelhece só a
  janela na TU de teste e verifica silêncio, resíduo zero, atividade nova exata, próxima janela, totais preservados e
  prefixo/ordem. Relatos: 5 casos/151 asserções em 6 execuções, 5 mutações, 18 execuções de storage-cache e
  `msvc-check` 1/1, 0 achados. Correspondem ao código e ao log de validação.
- **Limites preservados:** o harness não simula os escritores concorrentes nem a ordem dos chamadores de sessão. O
  evento entre o esvaziamento e a abertura tem a mesma tolerância de corte das leituras atômicas do relatório. A
  compilação MSVC real do macro e as duas partidas no mesmo processo continuam em `windows-pending.md`, sem rodada
  exclusiva nova. Não se declara a validação de produto encerrada.
- **Fora do diff:** R1-B3/S16-B2 são falhas das ferramentas de prova, não do contador de BackStats; Cache-B1 continua
  no backlog. Nenhum crítico novo nesta peça.

**Rodou:** só leitura do delta, de todos os efeitos do corpo e dos testes/relatos; nenhum teste repetido.
**Não rodou:** harnesses/mutações/sanitizers já relatados, MSVC ou jogo. Próximos ids: Stats-B2/D1.

### 3.34 Parecer do desenho e diff dos níveis sobre `49b4dc1` (revisor, 2026-11-14)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. Caixas 29/30, faixa `3e19b3f..4be408d`.

- **Desenho e prioridade (verificado):** reduz o volume de diagnóstico sem mudar contadores ou decisões por draw;
  seleção pura ao lado do relatório, sem dono/thread novo. A troca explícita de `2` para nível médio está nos perfis,
  documentação e harnesses; `verify` preserva o modo interno 2 e a serialização dos carimbos. Desconhecidos geram erro
  em `BeginSession`, com o log vivo. Os oito alarmes definidos em 3.30 preservam as recusas e guardas listadas.
- **Diff (verificado):** cada ramo de `STATS_LINE` avalia os argumentos; o esvaziamento e a filtragem continuam tomando
  os contadores. Os dois totais de processo usados como alarme avançam também no esvaziamento. A tabela independente
  do teste confere 6/16/32 linhas e a ordem; casos cobrem os oito alarmes, os não alarmes, o resíduo e o cabeçalho.
  `MeshStats::Report` entrega as recusas dos mesmos valores tomados; `LinePrints` é consultado ao criar pipeline.
- **Serviço AM (verificado por leitura):** `IVi2Session::HandleSyncRequest` usa o `LockService` da base no caminho
  registrado de `QueueNativeImage`; o contador simples é serializado. `kernel.CloseServices` destrói os servidores,
  cujo destrutor espera os processadores e solta as sessões, antes de `ReportHealth` em `ShutdownMainProcess`.
  O total é da sessão VI2, como o texto novo declara. Frequência e total exato em jogo continuam sem observação;
  o FE não passa pelo caminho. O limitador reutiliza `Common::LogBudget`.
- **Ferramenta e perfis (verificado):** leitura por cabeçalhos conserva o fallback para logs antigos; a lista nova do
  PowerShell reutiliza a junção existente, permitindo `1,2`. A mudança do trecho de memos acompanha `verify`.
- **[D] Stats-D1:** `perf_report.py`, `health_lines` e `analyse`, atribui qualquer campo ausente a “outside the level”
  quando o nível é abaixo de `full`, mesmo que o grupo daquele campo tenha sido solicitado ou que o build ainda não
  possua o campo. (Verificado por leitura das condições, que não consultam grupos.) A ausência continua explícita,
  sem número inventado, portanto não bloqueia. Alternativa: dizer “not in this log; level basic, groups ...” sem
  atribuir a causa quando ela não é conhecida; não requer copiar a tabela de níveis para o Python.
- **Fora do diff:** nenhum crítico novo. A hipótese de compilação lenta do driver em 7.9.57/58 está corretamente
  limitada; uma partida com cache quente não prova frequência universal da primeira compilação.

**Rodou:** só leitura de desenho, diff, testes, mutações e relatos; contagem direta no gzip do FE `120613`:
1 anúncio, 10 cabeçalhos e 6 linhas de desempenho em cada bloco, coerentes com 3.33; `git diff --check` limpo.
**Não rodou:** suítes/mutações já relatadas (13/368, 13 mutações, storage 28 casos/29 mutações dirigidas, Python 33,
FrameStats 75/5380, mesh 11/98), `msvc-check`, PowerShell ou jogo. MSVC e básico no FE são evidência do usuário em
3.33; médio/verify, alarmes em jogo e serviço AM seguem como limites do lote, sem rodada exclusiva nova.

