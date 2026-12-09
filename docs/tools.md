# Guia de ferramentas, medição e chaves

Guia único para compilar, testar, medir e depurar o Vibeden no Windows e na nuvem.

---

## 1. Windows: build, deploy, execução e testes (`tools/windows/vibeden.ps1`)

Pastas na máquina do usuário:
- `E:\EmuRoms\Emuladores\Vibeden` — instalação (`vibeden.exe`, `vibeden-pai.exe`, `user\`, `logs\`).
- `E:\GitRepos\Vibeden` — árvore principal (`Main`, acompanha `dev`).
- `E:\GitRepos\Vibeden-pai` — segunda árvore (`Pai`) para o braço antigo/âncora em A/B.
- `E:\GitRepos\vibeden-tools` — cópia fora das árvores do `vibeden.ps1` e `vibeden.local.psd1`.

| Comando | O que faz |
| --- | --- |
| `vibeden.ps1 status` | Commit de cada árvore, executáveis instalados e perfis disponíveis |
| `vibeden.ps1 all` | Fast-forward para `origin/dev`, configure, build `Release` MSVC e deploy |
| `vibeden.ps1 build` / `deploy` | Só compila (`-Fresh` limpa cache CMake) / só instala (nunca mexe em `user\`) |
| `vibeden.ps1 pai -Commit <sha>` | Faz checkout destacado na árvore `Pai`, compila e instala `vibeden-pai.exe` |
| `vibeden.ps1 run -Profile <spec>` | Executa com ambiente limpo (sem herdar `EDEN_*`), salva log + `.info` + CSV + resumo `perf_report` (com `log volume`: sem estatísticas, avisa de linha que se repete a partida toda) |
| `vibeden.ps1 run -Profile medio -Game <caminho> -DebugServer` | Abre o jogo direto com servidor de depuração (`127.0.0.1:6545`) |
| `vibeden.ps1 tests [-Filter '<tag>'] [-Scenarios]` | Compila e roda `tests.exe` em `build-tests` (não toca o executável do jogo) |
| `vibeden.ps1 logs -Push` / `logs -Pack` | Envia logs + CSVs para o branch remoto `logs` / empacota zip local. Os dois podam depois (`tools/logs-prune`): `logs\archived` e, no push, o branch |

**Perfis** (`tools/windows/vibeden.profiles.psd1`): `play` (sem variáveis), `base` (`EDEN_BACK_THREAD_STATS=1`),
`medio` (`=2`), `full` (`=3`), `verify`. Podem ser compostos na linha de comando:
`medio EDEN_POLICY=guest_read_protection=owner`.

**Cache de shaders:** ao testar mudança de tradução de shaders, renomeie (não apague)
`<instalação>\user\cache\shader\<title_id_minúsculo>\` antes da partida (Ocarina: `0400486024dec000`).

**Mods de dados (não código):** `tools/windows/mods/<ID>/` (ex.: mod `60 FPS` do FE em `04007EF01F8AE000/`).

---

## 2. Medição de desempenho e diagnóstico

### Pontos de medida dos jogos de referência
- **FE (`04007EF01F8AE000`, carregado pela pasta → `main (64-bit)`):** save na praça, ~35–60 s parado.
- **Ocarina (`0400486024DEC000`):** save **embaixo da sacada**, câmera intocada, 60 s parado (janela estacionária:
  `end-36..end-2`; nunca comparar em absoluto com partidas antigas "na sacada").
- **Bananza (`040074A01BF12000`):** parado ~40 s na caverna.
- **Pokopia (`0400A3A01EE4C000`, carregado pela pasta):** leve, 60 FPS.

### Análise de logs e métricas (`tools/perf-report/perf_report.py`)
```sh
python3 -I tools/perf-report/perf_report.py <log>[.gz] --summary [--from S --to S]
```
- **Ordem de decisão (`AGENTS.md` 7):** (0) cauda do trecho jogado sem carga (`>40/50/100 ms/min` e `1% low` — pede
  ~1.000 quadros); (1) tempo de quadro/FPS do CSV na janela, conferindo **draws por quadro** (diferença > ~1% = cena
  diferente); (2) repartição do quadro (trás ocupada, esperas de frente/jogo/locks); (3) trás por draw (cego a custo
  nas threads do jogo).
- Dois braços sempre **no mesmo dia**, com o mesmo nível de `EDEN_BACK_THREAD_STATS` (ou ambos `play`). A 1ª partida
  de um build novo aquece/compila shaders; vale a 2ª. Conferir configuração em `[Policy] effective`, nunca pelo nome do
  arquivo.
- **Atenção:** `EDEN_TEXTURE_TABLE_STATS=1` desabilita post de draws (`LendReason::Diagnostic`); nunca usar em medidas
  de `render_thread=on`.

### Outras ferramentas de diagnóstico
- **Overlay de threads:** mostra trabalho vs. giro (`front`, `back`, `render`, `worker`, `fence`, `game`) sem ligar
  `EDEN_BACK_THREAD_STATS`; `PoliciesOverlay` lista políticas fora do padrão.
- **Perfil de CPU (Visual Studio `.diagsession`):** converter **antes de recompilar** (precisa do PDB casado) com
  `python tools/diagsession-json/diagsession_json.py <captura>.diagsession`.
- **ETL de kernel Windows (esperas/bloqueios entre threads):** `python3 tools/etl-ledger/etl_ledger.py` (ver
  `tools/etl-ledger/`).
- **NVIDIA Nsight Graphics (captura de quadro):** lançar `vibeden-cli.exe` com `EDEN_POLICY=capture_compat=on` e
  desmarcar *"Coherent Memory Write Watches"* no Nsight.
- **RenderDoc (captura e inspeção por linha de comando):** `vibeden.ps1 run -Profile renderdoc`, depois
  `python -I tools/renderdoc/rdc.py capture|actions|draw|history|walk|script` (`docs/Debug.md`, "RenderDoc").
- **Simbolização de crash MSVC (Windows):** `python -I tools/windows/symbolize_pdb.py build/bin/vibeden.pdb <rva...>`
  (resolve RVA ou `modulo+0x...` em símbolo + arquivo:linha via `dbghelp.dll`).

---

## 3. Servidor de depuração (agente dirigindo o jogo no Windows)

Ligar com `EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` (só loopback; `0` escolhe porta livre) ou `vibeden.ps1 run -DebugServer`.
Prints opcionais em `EDEN_NX2_DEBUG_DIR=<pasta>`.

```sh
python -I tools/debug-server/debug_mcp.py --call '{"method":"status"}'
python -I tools/debug-server/debug_mcp.py --call '{"method":"screenshot","params":{"height":720}}' --out shot.png
python -I tools/debug-server/debug_mcp.py --call '{"method":"input_sequence","params":{"steps":[{"buttons":["A"],"frames":5},{"frames":60}]}}'
python -I tools/debug-server/run_route.py tools/debug-server/routes/ocarina-under-balcony.json
python -I tools/debug-server/ctl.py status|shot|press|seq|readmem|log|call|quit
```
Sem `--call`, `debug_mcp.py` roda como servidor MCP via stdio. Métodos: `status`, `frame_times`, `screenshot`,
`log_tail`, `log_filter`, `input`, `input_sequence` (em quadros apresentados), `speed_limit`, `read_memory`,
`search_memory`, `wait_stable` (no adaptador) e `quit`.

**Quadros não provam que o jogo roda:** um jogo que deu PANIC (`svcBreak`) segue apresentando a 60 Hz por outra
thread. `status` traz `guest_breaks` (desde o início do servidor); `wait_stable` e `run_route.py` param com erro quando
passa de 0, e o print de cada `expect` precisa ser conferido de fato (a cena certa, não só um quadro).

---

## 4. Verificação na nuvem (quando Windows/MSVC não estiver disponível)

Se o ambiente real (Windows/MSVC/jogo) estiver disponível, prefira validação direta nele (`AGENTS.md` 0). Na nuvem:

- **Dependências base:** `sudo apt-get install -y catch2 libboost-dev libfmt-dev` (mais `libvulkan-dev` para
  `query-segments-harness`; para `qt-check`: `qt6-base-dev qt6-base-dev-tools qt6-charts-dev libsimpleini-dev
  nlohmann-json3-dev libssl-dev`).
- **Aproximação MSVC (C++):** `sh tools/msvc-check/run.sh <base>` → exigir 0 achados.
- **Frontend Qt (`src/yuzu/`):** `sh tools/qt-check/run.sh <base>` (`--all` ao mudar header comum) → 0 `fail`.
- **Shaders (`shader_recompiler/`):** `NATIVE_MESH_SIRIT=<sirit v1.0.5> sh tools/native-shader-harness/fingerprint.sh check`
  (`write` ao atualizar `RECORD_REVISION`/`TRANSLATION_REVISION` ou `docs/dumps/shaders.zip`).
- **JIT A64 (`src/dynarmic/`):** `python3 -I tools/jit-oracle/jit_oracle.py` a cada mudança no JIT, antes do push
  (`--help`: cobertura e opções). Compara a árvore de trabalho com o JIT de antes das otimizações em programas ARM64
  aleatórios (tudo ligado, padrão, tudo desligado, chaves sorteadas) e roda um alocador instrumentado (despejo
  forçado, pool do tamanho do Windows, alocação depois de salto emitido). Exigir `RESULT: no difference found`
  (saída 0). Não cobre os registradores fixados (só Windows) nem FPSR; 1º build ~3 min em 4 núcleos, depois
  incremental (segundos).
- **Guardas rápidos de repo:**
  - `python3 -I tools/docs-check/docs_check.py --check` e `--commits <base>..<head>`
  - `python3 -I tools/code-index/code_index.py --check` (`--skeleton` imprime linhas faltantes)
  - `python3 -I tools/logs-index/logs_index.py --check` (regenera `docs/logs/INDEX.md`)
  - `python3 -I tools/logs-prune/logs_prune.py folder <pasta> --dry-run` / `branch --repo . --rev origin/logs
    --dry-run` (o que a regra de retenção tiraria: nada dos `--keep-days` dias antes da partida mais nova — 1 no
    branch, `LogsKeepDays` = 3 na pasta local, repetição e partida que não abriu jogo incluídas —, depois por jogo
    8 de trabalho sem repetição de build e braço, e o histórico de desempenho fora da conta; regra no docstring. Só
    olha `logs\archived`, nunca `logs\` nem subpastas. Sem `--dry-run`, `folder` apaga e `branch` devolve um commit
    sem mover ref — quem chama é o `vibeden.ps1`)
  - `python3 -I tools/stats-sites/stats_sites.py --check` (ao tocar sondas de `BackStats`)
  - `python3 -I tools/host-profile/host_profile.py check` (fatos Vulkan em `docs/reference/host-*/`)
  - `python3 -I tools/dumps/shader_zip.py` / `pipeline_cache.py` (corpus em `docs/dumps/`)

### Harnesses principais (rode só os que cobrem o código tocado; leia contagem de casos)
| Área tocada | Harness (`tools/...`) | Notas |
| --- | --- | --- |
| Políticas L4 (`policy_registry.h`) | `policy-harness/run.sh`, `mutants.sh` | Inclui `scenarios.py`, `diag_skip.h`, `compute_write_order.h` |
| `FrameStats`, `render_thread`, `page_ledger`, `render_view` | `frame-stats-harness/run.sh` + scripts `*-mutants.{sh,py}` | Passar nomes de mutantes tocados como argumento |
| `BackStats` (`back_thread_stats.cpp`) | `back-stats-harness/run.sh`, `mutants.py` | Rodar ao mudar padrão de política ou linha de relatório |
| `GPUDirtyMemoryManager` / `EDEN_LIST_DIAG` | `list-diag-harness/run.sh`, `command-list-harness` | `-O2`, TSan, ASan+UBSan (grãos 4 e 64) |
| Escritas CPU / listas GPU / hooks de cache | `gpu-written-lists-harness/run.sh`, `mutants.py`, `hooks_mutants.py` | Extrai hooks reais de `buffer_cache.h`/`vk_rasterizer.cpp` |
| `memory_tracker_base.h` / `word_manager.h` | `memory-tracker-harness/run.sh` | Inclui casos `[bw3-self]` |
| Queries / fences | `query-segments-harness`, `query-publication-harness` | `run.sh`, `mutants.py` |
| Uploads / staging / texturas | `upload-reorder-harness`, `upload-staging-harness`, `clear-cover-harness`, `bc-encoder-harness` | `run.sh`/`gpu.sh`, `mutants.*` |
| Shaders nativos / IR / mesh / HMMA | `native-shader-harness` (`run.sh`, `ir_suite.sh`, `fingerprint.sh`), `native-mesh-harness`, `mesh-state-harness`, `native-hmma-harness`, `native-interpolation-harness` | `ir_suite.sh` com filtro Catch2; SIGSEGV não conta como verde |
| Caminho quente (`PageFilteredRangeSet`, `FrontMethodClass`, `TIC`) | `cq-harness/run.sh`, `mutants.py` | — |
| Relógio / overlay / `ThreadBudget` | `wall-clock-harness`, `overlay-figures-harness`, `gpu-timestamp-harness`, `pipeline-key-harness` | — |
| JIT A64 (`src/dynarmic/`, backend x64) | `jit-oracle/jit_oracle.py` | Diferencial contra `01eafaa`; `--minutes N`, `--ref <rev>`; lê contagem de programas e a tabela por modo |
| Áudio / vídeo / kernel / misc | `nx2-audio-harness`, `audio-sink-harness`, `hwacod-harness`, `native-av1-harness`, `native-video-name-harness`, `address-arbiter-harness`, `sparse-vector-harness`, `qmd-harness`, `gpu-contract-harness` | — |
| Temas Qt / scraper | `theme-manifest-harness/run.sh`, `qt-library-harness/run.sh`, `metadata-scraper-harness/run.sh` | `schema_check.py` lê `docs/config/theme-v1.schema.json` |

**Não compilam na nuvem (listar na entrega; primeiro build real é no Windows):** `core/memory.cpp`, `core/core.cpp`,
`video_core/gpu.cpp`, `vk_*`, templates de `buffer_cache.h`, `back_thread_stats.cpp`, `list_diag.cpp`,
`frame_stats_session.cpp` e o que `msvc-check` marcar `not checked`.

---

## 5. Chaves de ambiente (`EDEN_*`) e políticas (`EDEN_POLICY`)

- **Políticas L4 (`EDEN_POLICY=nome=modo,...`):** a fonte única e sempre atualizada é
  `src/core/policy_registry.h` (~49 políticas, congeladas por processo, logadas em `[Policy] effective`).
  Apelidos ativos: `EDEN_DIRTY_GRAIN=4|64` (`held_write_grain`), `EDEN_INLINE_DEFER=0|1|2` (`inline_upload_defer`).
- **Principais chaves fora da L4:**
  - `EDEN_GPU_SPLIT=0|1|2` — 0: uma thread; 1: métodos na trás; 2 (padrão): também macros na frente.
  - `EDEN_FLUSH_DRAWS=N` — período de envio à GPU (padrão 128 no Switch 2).
  - `EDEN_GPU_HIGH_PARTS=máscara` — liga partes de precisão High em Fast (`video_core/accuracy_parts.h`).
  - `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=N` / `_SYNC_WINDOW_MIB=N` — janela de storage nativo (padrão 8 MiB; `0` = exato).
  - `EDEN_NX2_MACRO_REFRESH=1`, `EDEN_NX2_RESETFIX=0`, `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`, `EDEN_NX2_AV1_DECODER=gav1|ffmpeg`,
    `EDEN_MME_JIT=0`, `EDEN_NATIVE_FRONTEND=lower|ampere|auto|compare`, `EDEN_NO_HEAP_REUSE=1`.
  - `EDEN_JIT_OFF=nome,...|all` — desliga otimizações do JIT para bissecção num build (`dynarmic/common/jit_opt_off.h`:
    `superblock`, `irfold`, `bitfield`, `memdisp`, `leascale`, `xmmhints`, `fusecb`, `fpflags`, `fpucomis`, `termregs`,
    `selfloop`, `directpin`, `regmove`, `xmmfastmem`, `addlea`, `inlinersb`, `upperzero` ou só um consumidor dela: `uzstore`,
    `uzalias`); log `EDEN_JIT_OFF: off ...` (sem a variável ou `none`: todas ligadas).
- **Diagnóstico (desligado por padrão):**
  - `EDEN_BACK_THREAD_STATS=1|2|3[,grupos]` — estatísticas da trás + CSV de quadros (`video_core/back_stats_selection.h`).
  - `EDEN_NX2_DEBUG_SERVER=<host>:<porta>`, `EDEN_NX2_DEBUG_DIR=<pasta>` — servidor de depuração.
  - `EDEN_LIST_DIAG=pop,blk[,blkcmp]|cmd` — coerência de escritas seguradas / listas GPU (`blkcmp` faz `Finish`).
  - `EDEN_QUERY_SEGMENT_VALUES=1`, `EDEN_TEXTURE_TABLE_STATS=1`, `EDEN_DIAG_DELAY_{RENDER,BACK,FENCE}_US=N`.
  - `EDEN_GPU_TIME=1` — tempo de dispositivo por envio (timestamps): `[GpuTime]` (ocupação, buracos, dentro/fora de
    render pass) e `[GpuTimeArea]` (top 10 áreas) a cada 2 s. Interferência: 2 timestamps por render pass + 2 por
    envio; acima de ~2.500 envios/s descarta envios (contados) e subestima (`vk_scheduler.cpp`).
  - `EDEN_JIT_VERIFY_UPPERZERO=1` — confere em execução os bits altos que o JIT confia estarem zerados (`SetS`/`SetD`,
    aliases de `ZeroExtend`); loga `EDEN_JIT_VERIFY_UPPERZERO: miss` com pc do bloco, ponto e produtor, sem mudar o
    resultado. Interferência: `pushfq`, cópia de `xmm0`, shift e `ptest` por ponto de confiança.
  - `EDEN_RP_BREAKS=1` — quem encerra render passes: top 16 pilhas a cada 4 s em `[RpBreaks]` (endereço do marcador
    para simbolizar contra o exe). Interferência: `RtlCaptureStackBackTrace` + trava por fim de passo.
- **Experimentos descartáveis ativos hoje (`AGENTS.md` 4.1, desligados por padrão):**
  - `EDEN_CAPTURE_FAST=1`, `EDEN_UBO_GPU_PAGE_FILTER=1`, `EDEN_CONSUMED_EARLY=1`, `EDEN_IDLE_SUBMIT_US=N`,
    `EDEN_VOLATILE_PAGES=1`, `EDEN_LIST_DRAW_FRONT=1`, `EDEN_EARLY_LAND_FIRST=1`, `EDEN_KEEP_PAGE_FILTER=1`,
    `EDEN_HOST_TIMING_CPU=N`.
