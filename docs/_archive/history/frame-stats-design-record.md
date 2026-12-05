# Registro de `frame-stats-design.md`

Seções movidas de `docs/frame-stats-design.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/frame-stats-design.md -->

### 8.8 Verificação cruzada na primeira rodada

Lado a lado no mesmo log: a cadência do `[FrameStats]`, a contagem de "Native image queued for display" e (se `record_frame_times` ligado) o CSV do `PerfStats`. As
diferenças entre os três são resultado, não requisito (8.1).

### 8.11 Compilação, e o que só o build do usuário confirma

**Compila e roda na nuvem:** `frame_stats.h` e `tests/video_core/frame_stats.cpp`, pelo harness novo (`-O2`, ASan+UBSan, TSan). **Não compila na nuvem:** `renderer_vulkan.cpp`
(as três chamadas), `gpu.h`/`gpu.cpp` (acessor, membro, duas chamadas), `frame_stats_session.cpp` (só sintaxe) e o MSVC. **Só o build do usuário confirma:** `Start`/`NotifyShutdown` uma vez por jogo nos dois
modos de fechar; `GetGameName` no fim; `_wfopen(…, L"wbx")` na CRT do build do usuário (inclusive que a falha de existência seja `EEXIST`); o custo real do relógio, do mutex e do FrameStats em si
(8.7); o que a diferença entre as três cadências (8.8) significa.

**Defeito possível já existente, a registrar no handoff do planejador (não resolvido aqui):** ação de `RegisterGuestAction` com `this` de um `GPU::Impl` destruído, no `Host1x` entre
`core.cpp:458` e `:459` (8.4). Hipótese a conferir: quem é dono da `CDmaPusher` e quando a thread dela é juntada.

### 8.12 Decisões a aprovar

(a) o nome e a definição de 8.1; (b) dois contadores de saída antecipada, por `Hub`, sob `m` (8.2); (c) `Hub<Clock, Mutex>` **membro de `GPU::Impl`**, ciclo `Ocioso → Ativo → Fechado`, `Recorder` com acessor
`GPU::FrameStats()`, chamadas tardias contadas no `Hub` e registradas pelo destrutor do `Recorder` (8.4); (d) postos em inteiro e `n/d` para duração 0 no FPS e no 1% low (8.5); (e) cauda sem amostra separada
(8.5); (f) CSV exclusivo (`_wfopen(…, L"wbx")` / `fopen(…, "wbx")`), sufixo só em `existe`, `csv=OK` só depois do `fclose` (8.3, 8.6); (g) primeiro bloco pré-alocado no `Begin`, os seguintes na coleta, com
a interferência declarada (8.7); (h) o defeito possível de 8.4 fica registrado, não resolvido.

