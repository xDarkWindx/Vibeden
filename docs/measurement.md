# Medição e diagnóstico

Como medir em casa, o que cada número diz e que ferramenta liga o quê. O usuário roda; o planejador analisa. Veio de
`AGENTS.md` 7 em 2026-11-14, sem mudar o texto da seção 1. Regras que não mudam com a ferramenta: `AGENTS.md` 5 e 7.

| Assunto | Onde |
| --- | --- |
| Roteiro de uma rodada, ponto de medida, métricas na ordem em que decidem | seção 1 deste doc |
| Ferramentas de diagnóstico e a interferência de cada uma | seção 2 deste doc |
| Variáveis `EDEN_*` e a linha `[Policy]` | `env-switches.md` |
| O que as métricas medem e não medem (auditoria); âncoras e saldo | `perf-ledger.md` 0, 2 e 3 |
| Níveis e grupos do relatório de estatísticas da thread de trás | `back-thread-split-plan.md` 3.29 a 3.32 |
| CSV de quadros (FrameStats) | `frame-stats-design.md` |
| `EDEN_LIST_DIAG` (coerência das escritas seguradas) | `list-diag-design.md`, resumo e 12 |
| Ferramenta que tira os números do log e do CSV | `tools/perf-report/README.md` |
| Perfil de CPU do Visual Studio em JSON | `tools/diagsession-json/README.md` |
| Logs guardados das rodadas | `logs/INDEX.md`, `logs/README.md` |
| Build, deploy e perfis no Windows | `tools/windows/README.md` |

## 1. Medição em casa

- **Pastas na máquina do usuário:**

  | Pasta | O que é |
  | --- | --- |
  | `E:\EmuRoms\Emuladores\Vibeden` | instalação: executáveis (`vibeden.exe`, `vibeden-pai.exe`), `user\`, `logs\` |
  | `E:\GitRepos\Vibeden` | árvore principal (`Source`, `-Tree Main`), acompanha o `dev` |
  | `E:\GitRepos\Vibeden-pai` | segunda árvore (`ParentSource`, `-Tree Pai`), para o braço antigo de um A/B; o commit é fixado à mão |
  | `E:\GitRepos\vibeden-tools` | cópia do `vibeden.ps1` e do `vibeden.local.psd1`, fora das árvores para sobreviver a checkouts; **não é repositório git** |

  Para fixar o braço antigo: `vibeden.ps1 pai -Commit <hash>` (busca, faz o checkout destacado, compila e instala como
  `vibeden-pai.exe`; `tools/windows/README.md`). À mão: `git -C E:\GitRepos\Vibeden-pai checkout <commit>`, depois
  `build -Tree Pai` e `deploy -Tree Pai`. O `update`/`all` só avança a árvore principal. Um `vibeden.ps1` novo no repositório só chega ao
  `vibeden-tools` quando o usuário o copia.
  Fora de uma bissecção, a árvore pai fica na âncora do FE (`docs/perf-ledger.md` 2), para que qualquer rodada com o FE
  possa incluir uma partida dela sem recompilar.
- O usuário compila e roda com `tools/windows/vibeden.ps1` (perfis em `vibeden.local.psd1`, `Release`). Logs em
  `logs\` da instalação, cada um com um `.info` (árvore, commit, tipo de build, variáveis, e o resumo da partida que o
  script imprime ao fechar o jogo) e o CSV de quadros. As rodadas chegam por `vibeden.ps1 logs -Push`, que as manda para o
  branch `logs` (o usuário diz o hash curto; como ler: `docs/logs/README.md`); o zip de `logs -Pack` é a alternativa.
- **Duas cópias do FE na máquina do usuário (2026-11-12):** a **de medida** é carregada pela pasta (arquivo `main`), com o
  save na praça; o log a mostra como `Booting game: 04007EF01F8AE000 | main (64-bit)`, sem o nome do jogo, porque
  título carregado pela pasta não traz metadados (o ID continua certo). A outra é a que o usuário joga normalmente,
  com outro save: partida dela não serve de medida da praça. O Pokopia também é carregado pela pasta.
- Ponto de medida: FE ~25 s depois de carregar o save, parado; Bananza ~40 s parado na caverna; Ocarina ~30 s parado **embaixo da sacada**, onde o
  save novo começa, com a câmera fixa desde o load, sem ajuste nem servidor de depuração (usuário, 2026-11-25: na sacada o
  save abria com a animação do Link olhando para baixo e a câmera tinha de ser reajustada). **Partidas na sacada (até
  `52a8d3af`, `draw-path-plan.md` 32.176) e embaixo dela (desde `191f87a1`, 32.181) não se comparam em absoluto**;
  fechar pelo menu.
- `EDEN_BACK_THREAD_STATS=1` nos dois braços de um A/B.
- **Alinhamento (desde 2026-11-17):** a janela são os **5 últimos relatórios da cena** (o trecho acima de 40 mil draws/s),
  sem o derradeiro, que pode pegar o menu; o começo da cena mede o aquecimento depois do save, não a cena. O
  `perf_report` avisa quando o custo por draw ainda muda mais de 5% dentro da janela; `--early` dá a regra antiga (os 5
  logo depois do início), para reproduzir números já escritos. **Fique 60 s parado na cena antes de fechar.** Cena
  que não chega a isso (Ocarina): janela dita em segundos do log.
- **Ferramenta:** `python3 -I tools/perf-report/perf_report.py <log>[.gz] ...` tira os números abaixo do log e do CSV e
  avisa quando a janela não é estacionária. Use-a em vez de contas à mão.
  **Desde 2026-11-29 `draws per frame` soma os draws emprestados (E) e os postados à Render** (`posting (E4): draws posted`);
  o `Back thread: N draws/s` sozinho, com `render_thread=on`, conta só os emprestados. Log sem a linha diz `posted: not in this log`.
  O antigo `us per draw` agora é **`back busy per draw`**: ocupação da trás dividida pelos draws (emprestados + postados), com
  compute, macros e esperas dentro do lote; não é custo de draw puro. Com `--from/--to`, média, p95 e cauda usam o mesmo
  intervalo pedido (a linha `window` diz); a cauda automática exige cena (algum relatório acima de `--threshold`) e conta
  emprestados + postados. `--summary` mostra o valor efetivo de cada política e sai com 1 se o self-check falhar.
  **Desde 2026-11-14 ela também imprime:** (a) em toda execução, a **cauda do trecho jogado** (a métrica 0 abaixo):
  com `--from/--to` sobre o trecho dado; sem eles, sobre um trecho automático (a maior sequência de relatórios com
  draws/s acima de 25% do percentil 75 da partida), **que inclui compilação de shaders e precisa ser lido antes de usar
  o número**; (b) com `--summary`, as linhas `health` (programas com acesso global não rastreado, bindings nulos por
  motivo, views nulas por motivo, índices além do pool, políticas fora do padrão). Aviso que o log raleia (os oito
  primeiros e depois potências de dois) se lê pelo **contador do próprio emulador** que a linha traz, não pelo número
  de linhas. O que um log antigo não tem aparece como "not in this log", não como zero.
- **Métricas, nesta ordem (auditadas em 2026-11-10, `docs/perf-ledger.md` 3; cauda à frente da média pelo usuário em
  2026-11-11):**
  0. **cauda no tempo de jogo, sem carga:** quadros acima de 40, 50 e 100 ms **por minuto** (frequência das quedas) e
     `1% low` (FPS médio do pior 1% de quadros: profundidade), no CSV, **sobre todo o trecho jogado** (parado e
     andando), excluídas as telas de carga. O usuário trocou o `0,1% low` pelo `1% low` em 2026-11-11: com partidas de
     30 s a 3 min o `0,1% low` é um quadro só. O `1% low` pede ~1.000 quadros (~30 s a 35 FPS) para ter 10 na cauda;
     com menos, diga quantos entraram;
  1. **tempo de quadro e FPS, do CSV de quadros na janela**, com os **draws por quadro** como prova de que as partidas
     são comparáveis (no FE, ±0,2%). É o que vai para o saldo. Ruído entre partidas no FE: ±0,5%;
  2. **repartição por quadro:** trás ocupada, espera pelo jogo (`front waiting for guest submissions`), espera da frente
     pela trás, espera das threads do jogo pelos locks dos caches. Diz **onde** o quadro piorou;
  3. **tempo da thread de trás por draw** (`busy` ÷ draws/s): localiza dentro da trás e só vale quando ela é o limite. É
     **cego a custo nas threads do jogo** (com as janelas do 7.9 em `0` o FE perde 35% do FPS e ele não se mexe). Entre
     partidas, ±0,5% na média dos cinco relatórios; um relatório solto varia 3 a 4%.
- `1% low` e `p99` das janelas do FrameStats (tamanho da opção de Debug, padrão 4 s; eram 5 s até 2026-11-12) são um quadro só: não decidem nada. A cauda (item 0) é sobre o trecho jogado inteiro;
  mediana e p95 da janela inteira servem para a média.
- As estatísticas custam até ~0,5 FPS no FE saudável. Perto do limite de uma meta, confirme com uma partida no perfil `play`.
- Uma rodada por configuração é triagem. Repita, alternando os braços, quando o resultado for inesperado ou decidir algo.
- O diagnóstico tem uma sessão por partida (validado em 2026-11-07): parar a emulação e carregar outra partida no mesmo
  processo começa uma sessão nova, sem estado da anterior.
- Confira a configuração de cada rodada pelas linhas que o log imprime (`held_write_grain = ...`, `[ListDiag] ligado`),
  não pelo nome do arquivo.
- **Perfil de CPU** (Visual Studio, Performance Profiler, "CPU Usage"): o usuário converte a captura com
  `python tools\diagsession-json\diagsession_json.py <captura>.diagsession` e manda o JSON, não imagens das telas. Converter
  **antes de recompilar**: o nome das funções vem do PDB, usado só quando o GUID bate com o da captura; sem isso o frame
  fica `módulo+RVA` e o JSON diz por quê. O que o JSON traz e o que não traz (espera e bloqueio não aparecem; pilhas que
  passam pelo JIT perdem os chamadores): `tools/diagsession-json/README.md`.

## 2. Ferramentas de diagnóstico

| Ferramenta | Liga com | Mostra | Interferência declarada |
| --- | --- | --- | --- |
| **Tempo por thread no overlay** (seção 2.1) | overlay de desempenho visível; nenhuma variável | trabalho e giro de cada thread da GPU e do núcleo do jogo mais ocupado, em ms por quadro; `limited by`; linha `[ThreadBudget]` no log a cada ~10 s | escondido: uma leitura relaxada onde um laço de espera começa a girar; visível: dois `rdtsc` por episódio de giro e uma chamada de sistema por thread a cada atualização do overlay; custo em FPS não medido |
| Estatísticas da thread de trás e CSV de quadros | `EDEN_BACK_THREAD_STATS=1` (níveis `2`, `3` e grupos; `back-thread-split-plan.md` 3.38) | relatório por janela, repartição do quadro, `Threads:` (trabalho e giro por thread), alarmes | o nível decide o que se mede: `basic` só contadores e carimbos em volta de espera, por quadro, por submissão e os dois de cada draw preparado, mais as bordas de giro e uma leitura do relógio de CPU por thread por relatório; spans, locks e callbacks do jogo no `medium`; `full` muda comportamento (dito no relatório); antes de 3.38 ~0,5 FPS no FE e ~1 FPS no Zelda (observação do usuário); o `basic` novo não foi medido (partida `play` contra `base` no Windows) |
| **Servidor de depuração** (`debug-server.md`) | `EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545`; `tools/debug-server/debug_mcp.py` | estado, FPS e tempos de quadro, print do quadro, log ao vivo, memória; **entrada por quadro**, para o agente chegar à cena e repetir o caminho em cada braço | desligado: um `getenv` por boot; sempre: um contador e um carimbo por quadro apresentado; ligado: `screenshot` copia um quadro como a tecla de print, `input` toma uma trava por leitura do controle; custo não medido |
| Coerência das escritas seguradas | `EDEN_LIST_DIAG=pop,blk[,blkcmp]` | o que a lista leu contra o que estava segurado | o `Finish` do `blkcmp` zera as queries de oclusão |
| Configuração efetiva | `EDEN_POLICY`; linha `[Policy] effective` do log | o valor de cada política e de onde veio | nenhuma |
| Releitura de macro do Switch 2 | `EDEN_NX2_MACRO_REFRESH=1` | — | muda o comportamento: é opt-in |
| Saúde da tradução e dos bindings | `perf_report.py --summary`, linhas `health` | acesso global não rastreado, bindings e views nulos por motivo, políticas fora do padrão | nenhuma (lê o log) |
| Captura de quadro | NVIDIA Nsight Graphics, Frame Debugger ao vivo (`EDEN_POLICY=capture_compat=on` no `vibeden-cli.exe`, seção 5) | draws, recursos e a lista de eventos (`events.csv`) | serializa o quadro; `capture_compat=on` desliga fastmem, descriptor buffer, aftermath, validation, apresentação/shaders assíncronos, `vk_pipeline_cache`, `render_thread`, `draw_sides=parallel` e `gpu_thread_placement=pin`; desmarcar "Coherent Memory Write Watches" no Nsight |

### 2.1 Tempo por thread no overlay (planejador, 2026-11-23; `63c138d9`, `3e019424`, `89663f4b`, merge `43f7b198`; relato de subagente, diff lido; sem build do Windows)

Pedido do usuário: ver no overlay quanto cada thread gasta, como o Fritchii, sem pagar o custo das estatísticas.
Decisão de custo por camada: `plan.md` 4.

- **Fonte:** as threads se registram pelo nome em `Common::SetCurrentThreadName` (`common/thread_budget.h`); o overlay lê
  o tempo de CPU de cada uma ao atualizar (`QueryThreadCycleTime` no Windows, com queda para `GetThreadTimes`). Porte do
  `frame_budget` do `xFritchx` `c36d853`.
- **O que difere da referência:** tempo de CPU inclui o giro em `Pause`, que aqui é grande (a Render gira ~10 ms por
  quadro, `draw-path-plan.md` 32.162). Cada thread soma o tempo em que girou esperando, carimbado só nas bordas do laço
  de espera (`ThreadBudget::SpinBegin` e `SpinEnd` em `GpuSplit::WaitForBack`, `GpuSplit::BackLoopImpl`,
  `FrontWake::Poll` e nas esperas do `Channel` da Render), e o overlay mostra **trabalho = CPU − giro**, com o giro ao lado.
- **Linhas:** `front`, `back`, `render`, `worker`, `fence`, `game` (o núcleo mais ocupado), em ms por quadro
  (fração × 1000 / FPS do jogo); `limited by <thread>` quando o trabalho de uma passa de 85% do quadro
  (`ThreadBudgetView::LimitShare`). Grupo sem thread não aparece.
- **Primeira captura no Windows (`64b0137f`, usuário, 2026-11-23):** as linhas aparecem e batem com o perfil de CPU de
  32.162 (trás 24,3 ms de trabalho, render 10,7 de giro). Dois defeitos corrigidos em seguida: o veredito dizia
  `limited by game`, porque o núcleo do jogo conta como CPU a espera ativa do próprio jogo (o jogo saiu do veredito); e a
  lista de políticas empurrava o overlay para fora da janela (o overlay só conta, `policies: N non-default`; a lista
  inteira, uma por linha e em colunas sem cortar, vai ao painel `PoliciesOverlay`, canto superior direito, ação própria).
- **Limites declarados:** o giro é medido em tempo de parede, então uma preempção no meio do giro baixa um pouco o
  trabalho (satura em zero); worker, fence e os núcleos do jogo não têm carimbo de giro; dormir não conta em nenhum dos
  dois. A linha de GPU ocupada da referência (timestamps por submissão) não foi portada.
- **Não compilado por nada:** `src/yuzu/render/performance_overlay.{h,cpp}` e `src/yuzu/main_window.cpp` (Qt); o ramo
  `_WIN32` de `thread_budget.cpp` só passou por mingw. O primeiro build do Windows é o teste.
- **Uso na análise:** a captura do overlay responde "qual thread limita" e "a espera sumiu ou mudou de lugar" sem
  partida com stats; o que derrubaria é a soma de trabalho e giro não bater com o perfil de CPU da mesma cena.

Ainda não existe: o verificador por amostragem; o relatório de saúde dentro do emulador.

## 3. Regras de medida (de `AGENTS.md` 7)

- Use `python3 -I tools/perf-report/perf_report.py` em vez de contas à mão; `EDEN_BACK_THREAD_STATS=1` nos dois braços.
- **Métricas, na ordem em que decidem:** (0) cauda do trecho jogado, sem carga: quadros acima de 40, 50 e 100 ms por
  minuto e `1% low`; (1) tempo de quadro e FPS do CSV na janela, com os draws por quadro como prova de que as partidas
  são comparáveis (é o que vai ao saldo); (2) repartição do quadro (trás ocupada, esperas); (3) tempo da trás por draw,
  que é cego a custo nas threads do jogo.
- Os dois braços no mesmo dia. Uma rodada por configuração é triagem: repita, alternando, quando o resultado for
  inesperado ou decidir algo. A primeira partida de uma build nova compila shaders: vale a segunda.
- Confira a configuração de cada rodada pelas linhas do log (`[Policy] effective`), não pelo nome do arquivo.
- Perfil de CPU chega como JSON (`tools/diagsession-json`), convertido antes de recompilar; nunca como imagem.

## 4. Investigar um defeito visual (de `AGENTS.md` 8)

Ache a **primeira divergência**; não saia ligando precisão (`docs/architecture-plan.md` 4.1).

0. Se um fork de referência mostra a cena certa, o defeito está na diferença contra ele: veja as capturas em
   `docs/logs/`, procure o sintoma no histórico dele e confira se a correção existe aqui, antes de qualquer hipótese.
1. Reprodução identificável: build, driver, configuração efetiva, cena, imagem esperada, momento.
2. Localização: não desenhado, desenhado errado, ou apagado depois.
3. Inspeção: draw ou dispatch, shader, recursos, formatos, dimensões, conteúdo antes e depois, queries, condição.
4. Experimento: mude **uma** política ou desligue um passe; registre a interferência da ferramenta.
5. Caso mínimo; só então decida entre bug de implementação, contrato incompleto ou handler específico.

Shader sem rejeição não é shader correto. Imagem borrada começa por resolução, mip/LOD, sampler e passes temporais;
objeto ausente começa por draw, argumentos, shader e oclusão. Ferramentas: `docs/measurement.md` 2.

## 5. Modo compatível com captura (`capture_compat=on`) — desenho curto (planejador, 2026-11-19; classe: localizada)

**Problema (verificado).** Ao dar *Launch* no Vibeden sob NVIDIA Nsight Graphics (para captura multi-frame de defeitos intermitentes como a piscada no Ocarina), seis mecanismos causam falha de captura/replay ou `EXCEPTION_ACCESS_VIOLATION`:
1. `cpuopt_fastmem` (`arm_dynarmic_64.cpp`, `arm_dynarmic_32.cpp`): page faults intencionais de Fastmem colidem com o handler de exceções / *Coherent Memory Write Watches* do Nsight.
2. `VK_EXT_descriptor_buffer` + `VK_KHR_buffer_device_address` (`vulkan_device.cpp`): endereços GPU crus quebram o replay offline de `.ngfx-capture` (`measurement.md` 2).
3. `NsightAftermathTracker` (`vulkan_device.cpp`) e Validation Layer (`renderer_vulkan.cpp`): conflitam com a layer de captura do Nsight Graphics.
4. `async_presentation` (`vk_present_manager.cpp`, `vk_swapchain.cpp`): apresenta fora da thread de gravação e confunde limites de quadro.
5. `use_asynchronous_shaders` e `use_vulkan_pipeline_cache` (`vk_pipeline_cache.cpp`): compilação paralela e cache de pipelines em disco quebram rastreamento de estado.
6. Modos multi-thread experimentais (`render_thread=on/lent/verify`, `draw_sides=parallel`, `gpu_thread_placement=pin`): disputam threads/VMA com a captura.

**Mecanismo.** Política L4 `capture_compat=off|on` (padrão **`off`**, sem apelido) em `src/core/policy_registry.h`:
- **Resolução em `policy_registry.h`:** quando `capture_compat=on`, efetiva `render_thread = RenderThread::Off`, `draw_sides_parallel = false` e `gpu_thread_placement_pin = false` no `Snapshot`.
- **Pontos de leitura (todos apenas na inicialização; custo zero quando `off`):**
  1. `src/core/arm/dynarmic/arm_dynarmic_64.cpp` e `arm_dynarmic_32.cpp`: se `capture_compat`, força `config.fastmem_pointer = std::nullopt` e `config.fastmem_exclusive_access = false`.
  2. `src/video_core/renderer_vulkan/renderer_vulkan.cpp`: se `capture_compat`, passa `enable_validation = false` para `CreateInstance` e não cria `debug_messenger`.
  3. `src/video_core/vulkan_common/vulkan_device.cpp`: se `capture_compat`, remove `extensions.descriptor_buffer` via `RemoveExtensionFeature` antes do bloco que remove `buffer_device_address` quando `!extensions.descriptor_buffer`, e força `use_diagnostics_nv = false` (sem `NsightAftermathTracker`).
  4. `src/video_core/renderer_vulkan/vk_present_manager.cpp` e `vk_swapchain.cpp`: se `capture_compat`, trata `async_presentation` como `false`.
  5. `src/video_core/renderer_vulkan/vk_pipeline_cache.cpp`: se `capture_compat`, força `use_asynchronous_shaders = false` (desliga também `use_async_translation`) e `use_vulkan_pipeline_cache = false`.
- **Log (`AGENTS.md` 5.6):** no arranque do dispositivo Vulkan (`vulkan_device.cpp`), quando `capture_compat` está ativo, logar uma linha `LOG_INFO`: `[Policy] capture_compat=on: disabled fastmem, descriptor_buffer, aftermath, validation, async_presentation, async_shaders, vk_pipeline_cache, render_thread, draw_sides=parallel, gpu_thread_placement=pin`.
- **Uso no Windows (Nsight Graphics):** sempre usar **Launch** em `vibeden-cli.exe` (evita erro D3D9/ANGLE do Qt do `vibeden.exe`), jogo em *Arguments*, `EDEN_POLICY=capture_compat=on` em *Environment*, e desmarcar *"Coherent Memory Write Watches"* no Nsight.
- **Destino:** ferramenta permanente de diagnóstico (desligada por padrão); novos conflitos de captura descobertos depois entram atrás da mesma política.
- **Verificação:** `sh tools/policy-harness/run.sh`, mutantes novos/afetados em `tools/policy-harness/mutants.sh`, `sh tools/msvc-check/run.sh <base>` (0 achados), atualizar `docs/env-switches.md` no mesmo commit (`AGENTS.md` 4).


### 5.1 Parecer do diff sobre `ac68d9b` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum.

- **[D] CC-D1:** a linha `[Policy] capture_compat=on: ...` sai só em `vulkan_device.cpp`. Com o renderer OpenGL, fastmem e `render_thread` são desligados sem linha de log (`AGENTS.md` 5.1). Alternativa: logar também no ponto de leitura do JIT, ou só dizer no doc que o modo é Vulkan.
- **[D] CC-D2:** a linha lista tudo como desligado, mesmo o que já estava desligado ou não existe no aparelho (por exemplo `descriptor_buffer` sem a extensão). Efetivo e pedido se confundem na captura. Alternativa: logar só o que mudou.
- **[D] CC-D3:** `capture_compat=on` junto de `render_thread=on` ou `draw_sides=parallel` explícitos descarta o pedido sem erro; só `Describe` e a linha acima mostram os dois. O resolvedor poderia emitir aviso. Não trava: é diagnóstico opt-in.
- **Fora do diff:** nada. Conferi que `arm_dynarmic_32/64.cpp` só estreita `fastmem_pointer` (os ramos de `cpuopt_fastmem` seguem depois e só desligam mais); que `use_async_translation` deriva de `use_asynchronous_shaders` (`vk_pipeline_cache.cpp:462`), então cai junto; e que `descriptor_buffer` é removido antes do bloco que remove `buffer_device_address` (`vulkan_device.cpp:733-745`), sem sobra de uso (`vulkan_device.h:525`).
- **Padrão `off`:** as leituras são de inicialização (`Session()`), os `&&` curto-circuitam; nada no caminho quente.

**Rodou:** só leitura do diff e dos consumidores. **Não rodou:** `policy-harness` (sem `catch2` nesta nuvem; vale o relato 103×3×2 e 7/7 mutantes `cc-*` da linha do `validation-log.md`), MSVC, Nsight e jogo (Windows).
