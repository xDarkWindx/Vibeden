# Registro de `critical-path-study.md`

Seções movidas de `docs/critical-path-study.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/critical-path-study.md -->

## 1. Evidência medida da rodada `2026-11-21-ab-semana-824fb44` (CP-0)

Todas as partidas foram colhidas pelo usuário na **mesma cena** (Ocarina, sacada após o save, 1×, SMAA, ScaleForce,
`vram_usage_mode=Aggressive`, `astc_recompression=Bc3`, `accelerate_astc=Gpu`, `force_max_clock=false`,
`gpu_accuracy=Low`), no mesmo dia (2026-11-21):

### 1.1 Quadro consolidado das 5 partidas e 3 capturas sem estatísticas

| Braço / Partida | Build | Políticas ativas fora do padrão de `970b780` | Stats | FPS (CSV / Overlay) | Quadro médio (CSV / Overlay) | `1% low` (janela) | Draws/f | `Back` (`E`) busy/f | `Render` (`R`) busy/f | `Front` (`F`) drain wait/f |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **1. Antiga sem stats** (`105625_Pai_play_970b780`) | `970b7807` (15/11) | `gpu_written_lists=off`, `acquire=drain`, `macro_on_back=off`, `pin=off` | `off` | **22 FPS** (avg overlay) | **45,7 ms** (`46,97 ms` inst) | ~19 FPS | ~2.865 | **37,7 ms** (82,5% core) | — | **15,2 ms** spin + sono |
| **2. Antiga com stats** (`105258_Pai_base_970b780`) | `970b7807` (15/11) | mesmas de cima | `basic` | **21,54 FPS** (63..107s) | **46,4 ms** (med 46,2 ms) | 17,8 FPS | 2.866 | **37,5 ms** (80,8% core, `13,09 µs/d`) | — | **30,6 ms** (65,8%/s, 29.275 drenos/s) |
| **3. Nova Base + `pin` sem stats** (`anexo-oot-824fb44-pin-sem-stats-24fps.jpg`) | `824fb44e` (21/11) | `cut`, `split`, `auto`, `LW-2`, `mirror`, `snapshot`, `macro_on_back=on`, `noted`, `back-idle`, `quiet`, `BC-G1`, `BC-S1`, **`pin`** | `off` | **23–24 FPS** (avg 23, inst 24) | **43,0 ms** (`41,67 ms` inst) | 17,3 FPS | ~2.902 | ~32,0 ms (est.) | — | ~14,5 ms (est.) |
| **4. Nova Base + `pin` com stats** (`103726_Main_custom_824fb44`) | `824fb44e` (21/11) | mesmas do braço 3 | `basic` | **22,60 FPS** (63..83s) | **44,3 ms** (med 44,2 ms) | 19,6 FPS | 2.902 | **33,4 ms** (75,4% core, `11,50 µs/d`) | — | **15,3 ms** (34,6%/s, 2.778 drenos/s) |
| **5. Novo Combo sem stats** (`anexo-oot-824fb44-combo-sem-stats-20fps.jpg`) | `824fb44e` (21/11) | braço 3 + **`render_thread=on, inline, stale`** + `L4-0`/`L4-1` | `off` | **20 FPS** (avg 20) | **49,0 ms** (`50,00 ms` inst) | 16,6 FPS | ~2.897 | **36,4 ms** (74,2% core c/ spin) | **28,4 ms** (57,9% core c/ spin) | **25,3 ms** (51,7% core) |
| **6. Novo Combo com stats** (`103343_Main_custom_824fb44`) | `824fb44e` (21/11) | mesmas do braço 5 | `basic` | **21,34 FPS** (63..83s) | **46,9 ms** (med 46,7 ms) | 18,0 FPS | 2.897 (`82` lent + `2.815` post) | **34,8 ms** (74,3% core) | **17,2 ms** (36,6% busy s/ loop) | **17,7 ms** (37,7%/s, 2.614 drenos/s) |
| **7. Novo Combo + `verify`** (`103534_Main_custom_824fb44`) | `824fb44e` (21/11) | braço 5 + **`gpu_list_reads=verify, geometry_bind_memo=verify`** | `basic` | **21,30 FPS** (63..83s) | **46,9 ms** (med 46,8 ms) | 18,5 FPS | 2.838 (`78` lent + `2.760` post) | **33,8 ms** (72,0% core) | **15,9 ms** (33,9% busy) | **17,3 ms** (36,9%/s, 3.417 drenos/s) |

### 1.2 Verificações funcionais desta rodada (`103343`, `103534`, `103726`)

1. **`LW-2` passo (a) (`gpu_list_reads=verify` em `103534`):** **0 divergências** em `1.130 entradas/s` comparadas palavra por palavra contra o download exato (`verify: entries compared 1130/s, with different bytes 0/s`; `skipped inside a posted packet or a draw scope (must be 0) 0/s`; `tick not submitted (an error) 0/s`).
2. **`BC-G1` + `BC-S1` (`geometry_bind_memo=verify` em `103534`):** **0 divergências** (`verify mismatches (must be 0) 0 in the window`). Em modo `on` (`103726`), poupa `48.311/s` bindings de geometria (48,2%), `108.386/s` syncs de geometria (67,7%) e `125.899/s` syncs de storage (85,5%).
3. **`PD2-E5-I2` (`memory invalidate` em `103343`):** caiu de **`1.920/s` (`11,4 ms/s` de sono) para `9–14/s` (`0,0–0,3 ms/s` de spin+sono)** — redução de **99,4%**, cumprindo a meta (`< 500/s`).
4. **`guest_counter_read=inline` (`103343` vs `103726` e perfil de CPU):** zerou os **5,88 milhões/s** de callbacks `GetCNTPCT` no Core 0 (`counter reads 5878076/s → 0/s`), eliminando `6,48 ms/quadro` de C++ (`WallClock::GetCNTPCT` + `GetClockTicks`) do `CPUCore_0`.
5. **`L4-0` e `L4-1` (`103343`):**
   - `samples seals in a posted packet`: `cross 0/s; must be 0: full 0, slices 0, reset 0, other 0` (100% íntegro).
   - `run on E for samples room`: caiu de `1.885/s` para **`796–816/s`** (-57%), e os alcances no site `query` caíram de `1.964/s` para **`928–951/s`** (-52%).
   - A nova linha do `L4-0` (`E waited for R (spin + sleep, ms/s) by site`) revelou o tempo real de espera de `E` por `R`: **`135,3 a 138,7 ms/s` (`6,36 a 6,50 ms/quadro`)**, quase **9 vezes maior** que o sono (`14,3 a 17,9 ms/s`) que víamos antes.

---

## 2. Por que uma semana de otimizações deu apenas +2 FPS na Base e 0 no Combo? (CP-1)

A comparação direta dos dois perfis de CPU sem estatísticas (`970b780716-sem-stats.json` a 45,7 ms vs.
`824fb44e-combo-sem-stats.json` a 49,0 ms) e dos relatórios `105258` vs. `103726` vs. `103343` desmonta a ilusão de
que "cortar trabalho de uma thread reduz o tempo de quadro". Três fenômenos físicos explicam toda a diferença:

### Fenômeno 1: A dívida oculta de `gpu_written_lists=cut` (+37 draws/quadro e +4,1 ms/quadro de bloqueio síncrono)

O build antigo `970b7807` (de 15/11) rodava com **`gpu_written_lists=off`** (`positive entries 0/s`, `Finish 0.0/s`,
2.865 draws/quadro), porque `cut` só virou padrão depois para desenhar a folhagem/grama do Ocarina e o chão do Bananza.
No build novo `824fb44e`, `gpu_written_lists=cut` está **ligado por padrão**:
- Ele compõe **1.181 a 1.203 entradas/s** geradas pela GPU (+37 draws/quadro: `2.865 → 2.902`).
- Mesmo com `LW-1c` (`auto`) e `LW-2` (cópias no produtor), a frente gasta **`87,4 a 113,4 ms/s` (`3,9 a 5,3 ms/quadro`)**
  dentro do caminho de command lists escritas pela GPU!
- Por que `LW-2` não zerou esse tempo? A linha `producer copies (LW-2)` de `103726` e `103343` mostra o diagnóstico exato:
  - Em `103726` (`pin`), `2.002 páginas/s` de snapshot são lidas da cópia do produtor, mas **`1.773 páginas/s` (47% das
    páginas!) sofrem fallback para `DownloadMemory` + `Finish()`** porque mudaram depois do produtor:
    `changed since the producer 1773/s (draw 0/s, inline 25/s, clear 69/s, upload 106/s, CPU 1572/s, delete 0/s)`.
  - Como **1.572 páginas/s têm escrita de CPU (`WriteMemory` / `CachedWriteMemory`) na mesma página de 4 KiB** depois
    do dispatch produtor (ou durante a vida da página), `NoteListPageBufferMutation` marca a página inteira como
    `stale = true`, forçando `SnapshotGpuWrittenLists` a cair em `DownloadMemory` → **`111 a 159 Finish()/s`
    (`21,6 a 28,4 ms/s`)**, além de **`42,2 a 70,4 ms/s` esperando `copy_tick` com `buffer_cache.mutex` trancado**
    (`waits for copy ticks with the cache's lock held 42163..70439 us/s`)!
- **Resumo do Fenômeno 1:** Toda a economia que fizemos na thread `Back` na Base (`37,5 ms → 33,4 ms`, **−4,1 ms/quadro**
  graças a `pin`, `quiet_invalidations`, `BC-G1`, `BC-S1`, `macro_on_back`, `acquire_answer=noted` e `back-idle`) foi
  usada primeiro para **pagar os ~4,0 ms/quadro do `gpu_written_lists=cut`** (que não existia em `970b7807`) e ainda
  entregar **+1,1 a +2,0 FPS líquidos** (`46,4 → 44,2 ms` com stats; `45,7 → 43,0 ms` sem stats) com a imagem completa
  (folhagem desenhada).

### Fenômeno 2: A Lei da Folga Zero no Core 0 do Jogo (`guest_counter_read=inline` acelerou o spin-wait!)

Por que eliminar **5,88 milhões de chamadas/s** a `GetCNTPCT` (`6,48 ms/quadro` de C++ no `CPUCore_0`) deu **0,0 ms** de
ganho no quadro? Veja a tabela do `CPUCore_0` nos dois perfis de CPU sem estatísticas:

| Métrica do `CPUCore_0` | `970b7807` (`guest_counter_read=plain`) | `824fb44e` (`guest_counter_read=inline`) | O que aconteceu? |
| --- | ---: | ---: | --- |
| Utilização do núcleo pelo `CPUCore_0` | **95,0%** (`43,40 ms/f`) | **93,6%** (`45,87 ms/f`) | Continua cravado em ~94% de 1 núcleo |
| Tempo em `GetCNTPCT` + `GetClockTicks` | **16,63%** (`7,22 ms/f`) | **0,00%** (`0,00 ms/f`) | **100% eliminado pelo JIT inline** |
| Tempo no código JIT (`[no-module]`) | **61,00%** (`26,48 ms/f`) | **75,78%** (`34,76 ms/f`) | **Subiu +8,28 ms/f!** |
| Leituras lentas (`slow reads` em `cached pages`, 0 GPU-modified) | ~5,5 milhões/s | **6,46 milhões/s** (+17%) | O laço de espera do jogo girou 17% mais rápido! |

**Diagnóstico verificado:** O `CPUCore_0` do jogo está num laço do tipo `while (*semaphore_word < target) { now =
read_cntpct(); }` esperando a GPU terminar o quadro. Como `*semaphore_word` mora numa página marcada como `RasterizerCached`
(`HandleRasterizerDownload` custa 8,47% do Core 0, `6,46M/s` de `slow reads` com `0/s` GPU-modified), **tornar a leitura
do relógio instantânea dentro do JIT apenas fez o `while` do jogo rodar mais iterações por segundo (+17% de `slow reads`)
enquanto espera pela GPU!** O `CPUCore_0` **não está no caminho crítico** (`front waiting for guest submissions = 0,0 ms/f`).
Qualquer otimização no `CPUCore_0` tem **multiplicador 0,0× no FPS** enquanto a cadeia da GPU (`F → E → R`) for mais
lenta que a lógica do jogo (~13 ms/quadro no Fritchii v6.0).

### Fenômeno 3: Por que `render_thread=on` (Combo) é 2,6 ms/quadro MAIS LENTO que `render_thread=off` (Base+`pin`)?

Este é o achado mais importante de toda a bateria. Na Base+`pin` (`103726`), `E` sozinho faz o quadro todo em
**33,4 ms de trabalho** (quadro de **44,2 ms / 22,6 FPS**, ou **43,0 ms / 24 FPS** sem stats). Quando ligamos
`render_thread=on` (`103343` e perfil `824fb44e-combo-sem-stats.json`), dividimos o trabalho entre `E` e `R`, mas o
quadro **sobe para 46,9 ms (com stats) / 49,0 ms (sem stats)**!

A matemática dos perfis de CPU (`970b7807` vs `824fb44e-combo`) mostra para onde foi cada microssegundo:

| Componente na cadeia `E` / `R` | `970b7807` (`render_thread=off`, 1 thread `E`) | `824fb44e` (`render_thread=on`, `E` + `R`) | Diferença ($\Delta$) |
| --- | ---: | ---: | --- |
| **Trabalho útil de `E`** (sem `Park` e sem spin de `BackLoopImpl`) | `37,68 - 4,72 =` **32,96 ms/f** | `36,35 - 5,31 (Park) - 4,29 (Loop) =` **26,75 ms/f** | **−6,21 ms/f** em `E` |
| **Trabalho útil de `R`** (sem spin de `Channel::Loop`) | **0,00 ms/f** | `28,36 - 11,40 (Loop) =` **16,96 ms/f** | **+16,96 ms/f** em `R` |
| **Soma do trabalho útil (`E + R`)** | **32,96 ms/f** | **43,71 ms/f** | **+10,75 ms/f de imposto de divisão!** |
| **Espera de `E` parado esperando `R` (`Channel::Park`)** | **0,00 ms/f** | **5,31 ms/f** (perfil) / **6,43 ms/f** (`L4-0` log) | **+5,3 a 6,4 ms/f de serialização `E → R`!** |
| **Tempo total de `E` antes de liberar a Frente (` Trabalho_E + Espera_E_por_R `)** | **32,96 ms/f** | `26,75 + 6,43 =` **33,18 ms/f** | **+0,22 ms/f (ZERO ganho em `E`!)** |

Olhe para as duas últimas linhas dessa tabela. Elas explicam **tudo**:
1. Dividir o draw entre `E` e `R` tirou ~16,96 ms/f de trabalho de `E` e mandou para `R`, **mas adicionou +10,75 ms/f de
   imposto novo em `E` e `R`** (ver seção 3.3 abaixo: `CaptureHandles`, `NoteRenderTargets`, `RenderViewState::Fill` +
   `Pack`, `ApplyViewUpdate`, `GuardStreamWrite`, e a duplicação de `ConfigureSplitImpl`), de modo que o trabalho útil
   de `E` só caiu **6,21 ms/f** (e em relação à Base+`pin` de hoje, que já faz ~29 ms de trabalho útil sem `R`, o
   trabalho útil de `E` caiu apenas **~2,2 ms/f**!).
2. Em troca desses ~2,2 a 6,2 ms/f tirados de `E`, **`E` passa `5,31 a 6,43 ms/quadro` parado em `Channel::Park`
   esperando `R` esvaziar a fila de 64 pacotes** (4.786 a 4.863 alcances/s = **225 vezes por quadro**)!
3. Como `6,43 ms/f` de espera `E → R` é **maior** que a redução líquida de trabalho em `E`, **`E` com `render_thread=on`
   demora mais para consumir o anel do que `E` sozinho com `render_thread=off`!**

---

## 3. Caminhando o Caminho Crítico: Grafo (DAG) do Quadro no Ocarina (CP-2)

Para enxergar por que as threads não se sobrepõem, não basta olhar a média de `% busy` de cada thread: é preciso
caminhar as **arestas de bloqueio** que formam o **Caminho Crítico** ($T_{\text{quadro}} = \sum \text{segmentos em série}$).

### 3.1 O Grafo de Dependências e Bloqueios Síncronos (Estado Atual — Combo `824fb44e`, quadro de 46,9 a 49,0 ms)

```mermaid
flowchart TD
    subgraph Guest["Núcleos do Jogo (Fora do Caminho Crítico: F espera Guest 0,0 ms/f)"]
        G0["CPUCore_0..5: ~13 ms/f lógica útil + ~32 ms/f spin em página cached"]
    end

    subgraph Front["Thread 1: GPU Front (F) — 51,7% core (25,3 ms/f CPU: 16,7 ms trabalho + 8,6 ms spin)"]
        F_Parse["F1. DmaPusher + Macros 3D/Compute\n16,7 ms/f trabalho próprio:\n- FrontWrite / NoteFrontEntry: 5,2 ms/f\n- FrontRunMacro (alloc/free vector + JIT): 4,1 ms/f\n- CallMethod / Step / Push: 4,9 ms/f\n- Composição de command lists (LW-1/2): 2,5 ms/f"]
        F_WaitDrain["F2. BARREIRA SÍNCRONA F → E (2.614 drenos/s)\n17,7 ms/f F parada esperando E consumir tudo:\n- 1.592/s Acquire não satisfeito (QMD/3D report pendente)\n- 884/s Polls de Acquire (semáforo ainda não escrito)\n- 191/s Cut waits + 304/s List drains (páginas stale por CPU)"]
        F_WaitGPU["F3. BARREIRA SÍNCRONA F → GPU Host (LW-2)\n~3,3 ms/f F parada esperando copy_tick / Finish()\n(1.727 páginas/s mudadas pela CPU caem em DownloadMemory)"]
    end

    subgraph Back["Thread 2: GPUBack / Engine (E) — 74,3% core (36,4 ms/f CPU: 26,8 ms trabalho + 5,3 ms Park + 4,3 ms Loop)"]
        E_Work["E1. Trabalho próprio de E (26,8 ms/f):\n- TryPostDraw (buffer side + CaptureHandles + NoteRT + Fill): 10,8 ms/f\n- KeplerCompute (InlineUpload 2,5 ms + DispatchCompute 2,2 ms): 4,7 ms/f\n- Queries/Resets/WFI/Clear setup fora de draw: 4,2 ms/f\n- Despacho do anel + ProcessDirtyRegisters + CBData: 7,1 ms/f"]
        E_WaitR["E2. BARREIRA SÍNCRONA E → R (Channel::Park)\n4.863 alcances/s = 228 paradas/quadro!\n6,43 ms/f (138,7 ms/s) E parado esperando R:\n1. Query (799/s sem vaga de samples + 142/s outros): 1,95 ms/f (41,5 ms/s)\n2. WaitForIdle (1.700/s WFI síncronos): 1,48 ms/f (31,6 ms/s)\n3. LendDraw + corpo de Mesh em R (1.406/s mesh + 9/s tables): 1,42 ms/f (30,2 ms/s)\n4. Anel de 64 pacotes cheio (packet slot + draw slot): 1,52 ms/f (32,3 ms/s)"]
        E_WaitF["E3. BARREIRA E → F (Anel vazio em BackLoopImpl)\n4,3 ms/f spin + 9,4 ms/f sono = 13,7 ms/f E ocioso\nporque F está parada em F2/F3 ou processando macro grande!"]
    end

    subgraph Render["Thread 3: GPURender (R) — 57,9% core (28,4 ms/f CPU: 17,0 ms trabalho + 11,4 ms Loop spin)"]
        R_Work["R1. Trabalho próprio de R (17,0 ms/f = 36,6% busy):\n- PlayDraw (ConfigureSplitImpl texturas + PushImageDesc + DecodeTable): 11,5 ms/f\n- PlayOutsideDraw (CounterReportAt + WriteCounter + new/malloc + ClearOn + ApplyViewUpdate): 3,7 ms/f\n- Lent Draws (PrepareDraw completo de 1.406 mesh/s): 1,3 ms/f\n- MaybeSubmitAfterPlay / PlayPosted: 0,5 ms/f"]
        R_WaitE["R2. BARREIRA R → E (Channel::Loop vazio)\n11,4 ms/f spin + 18,5 ms/f sono = 29,9 ms/f R ociosa\nporque E parou num CatchUpRender ou esperou F!"]
    end

    subgraph Worker["Thread 4: VulkanWorker + GPU Host (27,5% core = 12,9 ms/f, Fora do Caminho Crítico exceto em F3/Finish)"]
        W_Sub["VulkanWorker: 1.128 submits/s (53 submits/quadro!)\nSubmitQueueTimeline 12,5% + PipelineBarrier 16% + RenderPass 14%"]
    end

    G0 -. "Submete GPFIFO (0,0 ms espera)" .-> F_Parse
    F_Parse -->|"Enfileira no anel GpuSplit"| E_Work
    F_Parse -->|"Acquire não satisfeito / Cut"| F_WaitDrain
    F_WaitDrain ==>|"BLOQUEIA F até E.consumed == write_pos"| E_Work
    E_Work -->|"Posta pacote no anel (64 slots)"| R_Work
    E_Work ==>|"BLOQUEIA E (228x/quadro: Query/WFI/Mesh/Slot)"| E_WaitR
    E_WaitR ==>|"Exige R.played == R.posted (ou vaga)"| R_Work
    R_Work -->|"Grava command buffer e Flush"| W_Sub
    W_Sub ==>|"Sinaliza timeline semaphore (copy_tick / Finish)"| F_WaitGPU
    F_WaitGPU ==>|"BLOQUEIA F e E (sob buffer_cache.mutex)"| F_Parse
    F_WaitDrain -. "Enquanto F drena, F não publica → E seca" .-> E_WaitF
    E_WaitR -. "Após R alcançar E, fila de R fica vazia → R seca" .-> R_WaitE
```

### 3.2 A Equação Exata do Caminho Crítico (Por que as threads se revezam em vez de sobrepor)

Em qualquer sistema de filas em pipeline ($F \to E \to R$), o tempo de quadro $T_{\text{quadro}}$ **só** se aproxima de
$\max(W_F, W_E, W_R)$ se as filas entre os estágios **nunca esvaziarem por barreira mútua (dreno)**.

Quando um estágio anterior executa uma **barreira de dreno** (`Drain` de $F \to E$, ou `CatchUpRender` / `LendDraw` de
$E \to R$):
1. **No dreno $F \implies E$ (2.614 vezes/s = 122 vezes/quadro):**
   - $F$ para de produzir e espera $E$ esvaziar o anel até a posição atual (`WaitForPosition`).
   - Quando $E$ termina aquela última entrada, **o anel $F \to E$ está 100% vazio**!
   - Agora $F$ acorda (8,6 µs depois) e precisa interpretar comandos e macros por ~64 µs (`drain end to next publish
     64,2 µs`) até publicar o próximo lote de palavras. Durante essa janela, **$E$ fica ocioso por falta de trabalho**
     (`back idle 18.396 vezes/s × 14,0 µs = 257,5 ms/s = 12,1 ms/quadro`!).
   - Logo, $F$ e $E$ ficam **mutuamente exclusivos** em todas as bordas de dreno:
     $$T_{\text{quadro}} = W_E + T_{\text{E esperando R}} + T_{\text{E esperando F (após dreno) + F esperando GPU}}$$
2. **No alcance $E \implies R$ (4.863 vezes/s = 228 vezes/quadro):**
   - A cada **12 draws postados** em média (`59.765 draws/s ÷ 4.863 catch-ups/s`), $E$ encontra uma operação que não
     pode postar (`WaitForIdle` 1.724/s, `LendDraw` de Mesh 1.406/s, `Query` sem espaço de amostras 796/s + 155/s
     outras queries, `MemoryFlush` 108/s, `BlitCopy` 85/s) — ou enche os 64 slots do anel `Channel<64>` porque um
     único draw postado vem acompanhado de ~2 pacotes `Query`/`Reset` (`172.503 pacotes postados/s ÷ 59.765 draws/s =
     2,89 pacotes/draw`, logo **64 slots cabem apenas ~22 draws**!).
   - Quando $E$ chama `CatchUpRender` ou `LendDraw`, $E$ estaciona em `Channel::Park` até $R$ consumir **todos** os
     pacotes pendentes.
   - Assim que $R$ termina o último pacote e acorda $E$, **o anel $E \to R$ está 100% vazio**! Enquanto $E$ processa
     registradores, compute, `WaitForIdle` ou a metade de buffer do próximo draw, **$R$ fica girando no vazio em
     `Channel::Loop` (40,2% de todo o tempo de CPU de $R$, `63,4% idle` nos stats)!**

### 3.3 Decomposição do "Imposto de `render_thread=on`" (+10,75 ms/quadro de CPU extra)

Por que a soma do trabalho útil de $E + R$ no Combo (`43,71 ms/f` no perfil) é **10,75 ms/f maior** que o trabalho de $E$
sozinho? O perfil `824fb44e-combo-sem-stats.json` lista cada parcela desse imposto novo:

| Sítio do Imposto de `render_thread=on` | Thread | % da Thread | Custo por quadro (`ms/f`) | Por que existe hoje? |
| --- | --- | ---: | ---: | --- |
| 1. `GraphicsPipeline::CaptureHandles` (`ReadBlockUnsafe` + `EvaluateIndexProgram` + `ResolveSingleRecord`) | `E` | 4,90% | **1,78 ms/f** | $E$ lê e resolve todas as tabelas de handles de textura para empacotar no slot, e depois $R$ decodifica e constrói a `CompactTextureTable` de novo! |
| 2. `RenderViewState::Fill` + `RenderView::Pack<3584>` (em `TryPostDraw`, `EndPostedPacket` de Query/Reset e `CatchUpRender`) | `E` | 6,16% | **2,24 ms/f** | Chamado **172.503 vezes/s** (em todo pacote postado: draw, report, reset, clear, barrier) **e ainda** em `CatchUpRender` (mesmo quando $R$ já estava em dia, como em `AccelerateInlineToMemory`: 2,32% de $E$!). |
| 3. `ApplyViewUpdate` (`memcpy` dos deltas de registradores no `view_engine`) | `R` + `E` | 2,96% (`R`) + 0,81% (`E`) | **1,14 ms/f** | Executado **172.503 vezes/s** em $R$, inclusive para `CounterReport` (`55.101/s`) e `CounterReset` (`54.704/s`), que **não leem nenhum registrador do `view_engine`**! |
| 4. `PostedDraws::NoteRenderTargets` (`GetSubmappedRange` + `memcmp` dos 8 color + depth RTs) | `E` | 3,38% | **1,23 ms/f** | Executado em todo draw e todo clear postado (`60.474/s`) para alimentar `macro_query_reads=stale`, traduzindo 9 endereços de RT mesmo quando os registradores de RT não mudaram desde o último draw! |
| 5. `GuardStreamWrite` em `ProcessCBMultiData` | `E` | 1,44% | **0,52 ms/f** | Executado a cada escrita de constant buffer (`368.068/s`) para checar `posted.marks` e páginas de shader. |
| 6. `CounterReportAt` alocando no heap (`operator new` + `std::deque<std::function>::emplace_back`) | `R` | 2,08% | **0,59 ms/f** | Cada `CounterReport` postado aloca no heap da CRT em $R$ (`RtlpLowFragHeapAllocFromContext` é 2,39% self de $R$). |
| 7. Duplicação de despacho (`TryPostDraw` + `PlayDraw` + `ReplayDetached` + duas chamadas a `ConfigureSplitImpl`) | `E` + `R` | ~6,5% | **~2,25 ms/f** | Cada draw entra em `ConfigureImpl` duas vezes (metade `Buffer` em $E$ gravando em `BufferCommands`, metade `Texture` + `ReplayDetached` em $R$). |
| 8. Sincronização atômica do anel `Channel<64>::Push` / `Loop` / `SamplesPressure` | `E` + `R` | ~3,0% | **~1,00 ms/f** | `172.503 pacotes/s` traficando entre núcleos físicos diferentes (3× mais pacotes que draws por causa dos `Query`/`Reset` avulsos). |
| **TOTAL DO IMPOSTO DE DIVISÃO (`E + R`)** | `E` + `R` | — | **~10,75 ms/f** | **Explica 100% da diferença de trabalho total entre 1 thread e 2 threads!** |

---

## 4. Árvore Determinística de Gargalos: O Caminho Crítico e os Próximos (CP-3)

Para sairmos de **22,6–24 FPS (~43–44 ms)** e chegarmos a **40+ FPS (sem R)** e **55+ FPS (com R)**, precisamos atacar
exclusivamente os nós que estão **no Caminho Crítico**, na ordem exata em que cada gargalo destrava o seguinte.

```mermaid
flowchart LR
    Start["Hoje:\nBase+pin = 22,6–24 FPS (43–44 ms)\nCombo = 20–21,3 FPS (47–49 ms)"]
    G1["GARGALO 1 (F ↔ E / GPU Host):\n1.1 LW-2 stale por CPU (1.727 pág/s → Finish/Wait 3,5 ms/f)\n1.2 Acquires que drenam por 3D report (1.474/s → 8,5 ms/f)\n1.3 FrontRunMacro alloc/copy (4,1 ms/f em F)"]
    State1["Após Gargalo 1:\nF drena < 400/s\nE não seca esperando F\nBase+pin sobe para ~31–34 FPS (~29–32 ms)"]
    G2["GARGALO 2 (Barreira E → R: 6,43 ms/f Park):\n2.1 Carregar Query+Reset no pacote do Draw (CARRY_OPS: corta 110k pacotes/s e esvaziamento do anel)\n2.2 Postar WaitForIdle (1.724/s = 1,48 ms/f)\n2.3 Postar Mesh Draws (1.406/s = 1,42 ms/f)"]
    State2["Após Gargalo 2:\nE para em Park < 0,8 ms/f\nR sobrepõe de verdade com E"]
    G3["GARGALO 3 (Imposto de E em render_thread=on: 5,8 ms/f):\n3.1 Pular SyncViewEngine em CatchUpRender já em dia (1,1 ms/f)\n3.2 Memoizar NoteRenderTargets por dirty flag de RT (1,1 ms/f)\n3.3 Sem Pack/ApplyViewUpdate em Query/Reset carregados (1,8 ms/f)\n3.4 Pipeline key clean + UBO slot keep em E (2,5 ms/f)"]
    State3["Após Gargalo 3:\nTrabalho de E cai de 26,8 para ~16–18 ms/f\nCombo passa a Base e atinge ~42–48 FPS (~21–24 ms)"]
    G4["GARGALO 4 (Teto de R e do Draw: ~17 ms/f):\n4.1 Occlusion flags / CounterReport sem std::function heap alloc (1,8 ms/f)\n4.2 Memo exato de views/tabelas compactas em R (3,5 ms/f)\n4.3 Despachos de compute postados a R (2,2 ms/f saem de E)"]
    Goal["Meta Final:\nE ~15 ms/f ‖ R ~15 ms/f ‖ F ~15 ms/f\n55–60 FPS (~16,7–18,5 ms)"]

    Start --> G1 --> State1 --> G2 --> State2 --> G3 --> State3 --> G4 --> Goal
```

Abaixo está o raio-X de cada um dos **4 Gargalos em Cascata**, com a evidência medida nos logs de hoje, o arquivo e
símbolo exatos no nosso código, o que a referência (`xFritchx` v6.2) faz, e quanto cada um libera no caminho crítico.

---

### GARGALO 1: A Serialização `Front (F) ↔ Engine (E) ↔ GPU Host` (Vale para Base+`pin` E para Combo)

Mesmo sem `render_thread`, o nosso quadro Base+`pin` custa **44,2 ms** enquanto o Fritchii v6.2 com **`ONEF=0` (sem
render thread!)** faz **24,4 ms (41 FPS)** na mesma máquina (`32.32`). Onde estão esses **19,8 ms/quadro** que perdemos
ainda com duas threads (`F` e `E`)?

Eles estão divididos em **duas metades exatas**:
- **Metade 1A (`F` parada e `E` secando após cada parada: ~10,8 ms/quadro de `E not busy`):**
  1. **`LW-2` perde 47% a 63% das cópias por `CPU writes over GPU words` (`1.572 a 1.885 páginas/s`):**
     - **Evidência (`103726` e `103343`):** `producer copies (LW-2): snapshot pages read from a copy 2002/s, downloaded
       instead: changed since the producer 1773/s (CPU 1572/s); waits for copy ticks with the cache's lock held 42,2 a
       70,4 ms/s`; `Back thread waits: Finish 127 a 159/s, 22,8 a 28,4 ms/s`.
     - **Por que acontece no código (`src/video_core/buffer_cache/buffer_cache.h`, `NoteListPageBufferMutation`):**
       o jogo reutiliza buffers grandes de command list onde a CPU escreve novos cabeçalhos de command list em uma metade
       da página de 4 KiB enquanto a GPU escreveu argumentos (`3D macro` words) em outra sub-faixa da mesma página de
       4 KiB. Quando a CPU faz `WriteMemory` ou `CachedWriteMemory`, os bytes da CPU **já vão para `device_memory`**, e
       `gpu_written_registry` **já limpa os bits `gpu_written_words` da sub-faixa que a CPU sobrescreveu**! As palavras
       que continuam marcadas como `gpu_written_words` na página **não foram tocadas pela CPU** — a cópia do produtor
       gravada no `staging` daquela página **continua 100% válida para as palavras que ainda são da GPU**!
     - **O defeito do `LW-2` atual:** `NoteListPageBufferMutation` no ramo `CPU` (`WriteMemory` / `NoteCpuWriteApplied`)
       invalida a página inteira (`entry.stale = true`), obrigando `SnapshotGpuWrittenLists` a fazer `DownloadMemory` +
       `runtime.Finish()`! E para as páginas que acertam a cópia, `SnapshotGpuWrittenLists` ainda faz `split.Drain()`
       na frente antes de olhar se a cópia do produtor já estava pronta!
     - **Correção (`LW-2b`):** (i) escrita de CPU (`MutationKind::Cpu`) **não** marca a cópia do produtor das palavras
       da GPU como `stale` (pois `NoteCpuWriteApplied` já limpou de `gpu_written_words` todas as palavras que a CPU
       sobrescreveu, e `snapshot.Build` lê as palavras da CPU direto de `device_memory` e só lê do `staging` da cópia as
       sub-faixas que continuam em `gpu_written_words` — provável em `gpu_list_reads=verify`!); (ii) quando todas as
       páginas do corte têm cópia válida do produtor cujo `producer_position` já foi consumido por `E`
       (`WaitListCut()`), compor a foto direto das cópias **sem `split.Drain()` e sem `Finish()`**!
     - **Teto medido no caminho crítico:** elimina os `127–159 Finish()/s` (`22–28 ms/s`) + corta `split.Drain` de lista
       (`304/s`) = **~2,5 a 3,5 ms/quadro**.
  2. **`Acquire` de semáforo que drena por `3D report` (`513/s` fresh + `969/s` polls = `1.482 drenos/s`):**
     - **Evidência (`103726`):** `Acquire answer: fresh 2759/s: met by published QMD 529/s, QMD add 471/s, not met (then
       drained) 1702/s (not met by producer: QMD 481/s, QMD add 709/s, 3D report 513/s); polls 1063/s: not met 1052/s
       (3D report 969/s, QMD 83/s); equal acquires not met with the target already published: fresh 353/s, polls 333/s`.
     - **Olhe para esse número:** **`equal acquires not met with the target already published: fresh 353/s, polls 333/s`
       (686 drenos/s)!** E **`polls not met: 1.052/s (waits without a drain 0/s, valve drains 0/s)`**!
     - **Por que `waits without a drain` é `0/s`?** Porque em `Lote1-B1` desligamos a válvula de poll de 1 ms para
       `AcquireEqual`, mas deixamos desligada também para **`AcquireGreaterOrEqual` (`gequal`)**, onde a palavra é
       monotônica (`decreased = 0`)! Esses **1.052 polls/s** são o puller girando na mesma palavra de semáforo e
       **drenando `E` 1.052 vezes por segundo** enquanto o report 3D na GPU ainda não terminou!
     - **E por que `3D report` tem `0/s` de `met by a published release`?** Porque em `puller.cpp` / `maxwell_3d.cpp` nós
       publicamos na tabela `published_releases` as liberações do puller e de QMD (`30.6`), mas **não publicamos na
       tabela o payload dos reports de semáforo do Maxwell3D (`ProcessQueryGet` quando `sequence`/`payload` escreve o
       semáforo sem timestamp ou quando o report 3D aterrissa)**!
     - **Teto medido no caminho crítico:** cortar ~1.200 dos 2.711 drenos/s da frente (`341 ms/s` de `Split front
       waiting`) reduz a ociosidade de `E` (`back not busy 10,9 ms/f`) em **~3,5 a 5,0 ms/quadro**.
  3. **Alocação de heap (`new`/`free` de `std::vector`) em toda chamada de macro na Frente (`FrontRunMacro`):**
     - **Evidência (perfil de CPU `824fb44e` da thread `GPU`):** `FrontRunMacro` custa **16,15% da Frente** (`8,59%` via
       `CallMethod` + `7,56%` via `CallMultiMethod`), e dentro dele **`operator new` + `free_base` consomem `8,00%` de
       toda a thread `GPU` (`~2,0 ms/quadro`)** alocando e liberando `std::vector<u32>` a cada chamada de macro!
     - No Fritchii (`FRITCHII_FRONT_CALL_LEAN=1`), a chamada de macro que chega em `CallMultiMethod` lê o `std::span`
       direto da command list sem copiar nem alocar `std::vector`, e o buffer FIFO reutiliza a capacidade (`clear()`
       sem `free`).
     - **Teto medido:** **~1,5 a 2,0 ms/quadro** de CPU da Frente (reduzindo a janela `drain end to next publish` de
       `64 µs` para `~35 µs`).

- **Metade 1B (Trabalho próprio de `E` por draw na Base+`pin`: `33,4 ms/f` nossos vs. `23,0 ms/f` do Fritchii `ONEF=0`, diferença de `10,4 ms/f`):**
  Olhando a linha `Back thread draw spans (% of wall time)` de `103726` (`44,2 ms/quadro`):
  - `handles 7,4%` (`3,27 ms/f`) + `resolve 4,3%` (`1,90 ms/f`) + `push images 3,6%` (`1,59 ms/f`) = **6,76 ms/f no lado das texturas** (`CompactTextureTable::Build`, `ClassifyTableElement`, `VisitImageView`, `PushImageDescriptors`).
  - `stage buffers 7,4%` (`3,27 ms/f`) + `buffers 5,5%` (`2,43 ms/f`) + `storage bind 2,4%` (`1,06 ms/f`) = **6,76 ms/f no lado dos buffers** (`BindHostGraphicsUniformBuffer` lendo e copiando 16 KB/draw para o stream buffer).
  - `setup 3,5%` (`1,55 ms/f`) + `pipeline 1,2%` (`0,53 ms/f`) = **2,08 ms/f**.
  - `other busy 23,1%` (`10,21 ms/f`): despacho de ~78.000 métodos/quadro no anel (`BackLoopImpl` + `Execute`), `ProcessCBMultiData`, `CounterReport` (que aloca `std::function` no heap a cada draw!), `ResetCounter`.

---

### GARGALO 2: A Barreira Síncrona `Engine (E) → Render (R)` (`6,43 ms/quadro` de `Channel::Park` no Combo)

Enquanto `E` parar **228 vezes por quadro** (`4.863 alcances/s`) e esperar `R` por **`138,7 ms/s` (`6,43 ms/quadro`)**,
`render_thread=on` **jamais** dará ganho sobre `render_thread=off`.

A nova linha `E waited for R (spin + sleep, ms/s) by site` de `103343` (L4-0) nos dá o mapa cirúrgico, em ordem de
custo real medido:

| Pos. | Sítio de espera `E → R` (`103343`) | Taxa (`/s`) | Espera medida (`ms/s`) | Custo por quadro (`ms/f`) | Causa Raiz Verificada e Solução Definitiva |
| --- | --- | ---: | ---: | ---: | --- |
| **1º** | **`query` (`CatchUpRender`) + `packet slot` / `draw slot` (`BeginPostedPacket` / `TryPostDraw`)** | `941/s` catch-ups + `110.000/s` pacotes de query/reset | `41,5 + 26,3 + 6,0 =` **`73,8 ms/s`** | **3,46 ms/f** (54% de toda a espera `E → R`!) | **Causa dupla:** (a) cada draw com oclusão posta **3 pacotes separados no anel de 64 slots** (`CounterReset` 54,3k/s + `Draw` 59,2k/s + `CounterReport` 54,7k/s = `171.070 pacotes/s`!). Com 3 pacotes por draw, o anel de 64 slots enche a cada **21 draws** (`packet slot` + `draw slot` = `32,3 ms/s`), e cada pacote de query/reset empacota e aplica `RenderViewState` à toa! (b) `799/s` reports ainda estouram `SamplesPostBudget` (`run on E for samples room 799/s`), forçando `CatchUpRender(Query)` (`41,5 ms/s`).<br>**Solução (`PD2-CARRY`, equivalente a `FRITCHII_ONEF_CARRY_OPS=1`):** anexar `CounterReset` e `CounterReport` (`SamplesPassed`) como trailer (`carried_ops`) dentro do próprio `PostedSlot` do `Draw` (sem `RenderViewState::Fill` e sem `ApplyViewUpdate`, pois `SamplesStreamer` não lê registradores!), cortando os pacotes postados de **171.000/s para ~61.000/s** (-64% de pressão no anel de 64 slots e -110.000 `Fill`/`ApplyViewUpdate` por segundo!). |
| **2º** | **`wait for idle` (`CatchUpRender(WaitForIdle)`)** | `1.700–1.744/s` (81/quadro) | **`27,9–31,6 ms/s`** | **1,48 ms/f** (23% da espera `E → R`) | **Causa:** `RasterizerVulkan::WaitForIdle` (`vk_rasterizer.cpp:3368`) chama `CatchUpRender(WaitForIdle)` em toda barreira WFI do jogo, parando `E` 81 vezes por quadro.<br>**Solução (`PD2-WFI`, equivalente a `FRITCHII_ONEF_POST_IDLE`):** resolver/obter no `E` os destinos de buffer do `SyncWrites` pendente (sob `buffer_cache.mutex` de `E`) e **postar o `WaitForIdle` como pacote no anel para `R`** gravar a barreira e copiar os valores dos queries para os buffers já obtidos! |
| **3º** | **`parked for lent body` + `lend draw` (Mesh Draws emprestados)** | `1.398–1.406/s` mesh + `9/s` tables (66/quadro) | `28,4 + 1,8 =` **`30,2 ms/s`** | **1,42 ms/f** (22% da espera `E → R`) | **Causa:** draws de Mesh (`DrawMesh`, 1.406/s) ainda não usam `TryPostDraw` e caem em `LendDraw`: `E` precisa esperar `R` esvaziar a fila inteira e ainda fica estacionado enquanto `R` roda o `PrepareDraw` completo do mesh (`211 µs` por lent draw!).<br>**Solução (`RT-M1`, equivalente a `FRITCHII_ONEF_UNLEND` bit 32):** incluir `DrawMesh` em `TryPostDraw` (`E` faz o lado dos buffers do mesh + `CaptureHandles`, posta os parâmetros `draw_mesh_params`, e `R` grava o lado das texturas + `cmdbuf.DrawMeshTasksEXT`). |
| **4º** | **Demais sítios (`memory flush`, `stream guard`, `blit or copy`, `memory invalidate`)** | `117 + 14 + 84 + 14/s` | `1,4 + 0,9 + 0,4 + 0,3 =` **`3,0 ms/s`** | **0,14 ms/f** (2% da espera `E → R`) | Já foram reduzidos a ruído por `M1` (`stale`), `PD2-E5-G1` e `PD2-E5-I2`! **Não tocar mais neles.** |

---

### GARGALO 3: O Imposto de CPU em `E` sob `render_thread=on` (`~5,8 ms/quadro` cortáveis direto em `E`)

Uma vez que o Gargalo 2 tire as 228 paradas/quadro de `E → R`, `E` e `R` passarão a correr em paralelo. Nesse momento,
o tempo de quadro do Combo será governado pelo mais lento entre `E` e `R`:
- Hoje, sem o `Park` (`5,31 ms/f`) e sem o `BackLoopImpl` (`4,29 ms/f`), o trabalho próprio de `E` é **26,75 ms/quadro**,
  enquanto o trabalho próprio de `R` é **16,96 ms/quadro**.
- Logo, **`E` continuará sendo o gargalo da dupla `E ‖ R` (`26,75 ms` vs `16,96 ms`)** até cortarmos os impostos
  desnecessários que `render_thread=on` colocou em `E`:

1. **`PD2-CARRY` (do Gargalo 2, item 1):** ao carregar os 110.000/s de `CounterReport` + `CounterReset` como trailer do
   pacote de `Draw` em vez de pacotes separados com `EndPostedPacket` → `RenderViewState::Fill` + `ApplyViewUpdate`,
   cortamos **2,21% de `E` (`~0,80 ms/f`)** e **1,86% de `R` (`~0,53 ms/f`)** em `Fill`/`Pack`/`ApplyViewUpdate`.
2. **`CatchUpRender` quando `R` já está em dia (`render_thread->CaughtUp()`) sem `SyncViewEngine` redundante:**
   - **Evidência (perfil de CPU de `E`):** `AccelerateInlineToMemory` chama `CatchUpRender(BlitCopy)` ~3.000 vezes/s.
     Como `InlineToMemory` vem em rajadas sem nenhum pacote postado entre dois uploads, `R` **já está 100% em dia**
     (`CaughtUp() == true`, por isso `WaitForR` conta apenas `84/s`!), mas `CatchUpRender` executa `SyncViewEngine()`
     (`RenderViewState::Fill` + `Pack` + `ApplyViewUpdate`) e `SamplesPressure()` **em todas as 3.000 chamadas/s**,
     gastando **4,69% de toda a thread `E` (`1,70 ms/quadro`)**!
   - **Solução (`PD2-SYNC-DIRTY`):** manter uma flag booleana `bool view_synced_at_catchup` em `E` (limpa quando `E`
     escreve qualquer registrador rastreado ou suja flags do `view_engine`, ou quando um pacote é postado/emprestado). Se
     `render_thread->CaughtUp()` **e** `view_synced_at_catchup == true`, `CatchUpRender` não refaz `SyncViewEngine()`!
   - **Teto medido no perfil:** **1,4 a 1,7 ms/quadro** de trabalho puro de `E`.
3. **Memoizar `PostedDraws::NoteRenderTargets` quando os registradores de Render Target não mudaram:**
   - **Evidência (perfil de CPU de `E`):** `PostedDraws::NoteRenderTargets` consome **3,38% de `E` (`1,23 ms/quadro`)**
     (`2,48%` em `TryPostDraw` + `0,90%` em `Clear`), traduzindo `memory.GetSubmappedRange` para os RTs a cada um dos
     60.474 draws/clears por segundo!
   - **Solução (`PD2-RT-MEMO`):** os endereços e tamanhos dos 8 color targets e do depth target em `Maxwell3D::Regs` só
     mudam quando a flag dirty `RenderTargets` sobe (ou `channel_state` muda). Guardar as faixas traduzidas do último
     conjunto de RTs + `map_generation` e só re-traduzir quando `RenderTargets` estiver sujo; caso contrário, apenas
     atualizar o carimbo `last_packet` das páginas já memorizadas!
   - **Teto medido no perfil:** **~1,0 a 1,1 ms/quadro** de trabalho puro de `E`.
4. **Reuso rápido de Uniform Buffer por slot e época de página (`BC-U2`, equivalente a `FRITCHII_ONEF_UBO_KEEP=2`) +
   `PipelineClean` (`FRITCHII_ONEF_KEY_KEEP=2`):**
   - **Evidência (perfil de CPU de `E`):** `BindHostGraphicsUniformBuffer` + `UpdateGraphicsBuffers` +
     `CurrentGraphicsPipeline` consomem **12,5% de `E` (`4,54 ms/quadro`)** porque a cada draw `E` traduz, lê da memória
     do jogo e copia ~16 KB de uniformes para o stream buffer (5,34 UBOs × 3 KB/draw).
   - **Por que o `BC-U1` anterior falhou (`32.35`)?** Porque o `BC-U1` anterior lia os 16 KB da memória do jogo para um
     `scratch` e fazia `hash + memcmp` numa tabela global de **2,46 MiB** (estourando o cache L2 de 512 KiB do Ryzen
     5700X!).
   - **Como o Fritchii faz sem tocar no L2 e sem ler os 16 KB (`FRITCHII_ONEF_UBO_KEEP=2`):** guarda apenas **1 entrada
     por slot de UBO `(stage, index)`** (5 × 16 = 80 slots, cabendo em **3 KiB no cache L1**!) com `(device_addr, size,
     dirty_gen_sum, stream_offset, stream_epoch)`. Se o slot aponta para o mesmo `(device_addr, size)`, na mesma época
     do stream buffer (`tick == current_tick`), e a soma das gerações de escrita das páginas (`dirty_gen_sum`, a mesma
     de `BC-G1` **mais** uma geração incrementada em `WriteBlockCached` / `InlineMemory` / `UploadMemory`) não mudou,
     **reutiliza o `stream_offset` anterior em $O(1)$ sem ler a memória do jogo e sem `memcpy` nem `memcmp`**!
   - **Teto medido no perfil:** **~2,0 a 2,5 ms/quadro** em `E` (tanto no Combo quanto na Base+`pin`!).

---

### GARGALO 4: O Teto de `R` e do Preparo de Texturas/Queries (`~17,0 ms/quadro`)

Quando os Gargalos 1, 2 e 3 estiverem resolvidos:
- `E` cairá de `26,8 ms` para **`~17–19 ms/quadro`** de trabalho útil e `< 1 ms` de `Park`.
- `R` estará em **`~16,5 ms/quadro`** de trabalho útil.
- Nesse ponto (em torno de **42 a 48 FPS**, quadro de **21 a 24 ms**), **`E` e `R` empatam no caminho crítico**, e o
  próximo degrau rumo a **55–60 FPS (~16,7–18,5 ms)** passa a exigir cortar tempo em **`R` (texturas e queries)** e
  mover os dispatches de compute:

1. **Eliminar a alocação de heap (`std::function` + `operator new`) em `CounterReportAt` / `WriteCounter` (`R` no Combo, `E` na Base):**
   - **Evidência (perfil de CPU de `R`):** `PlayOutsideDraw → CounterReportAt` consome **6,55% de `R` (`1,86 ms/quadro`)**,
     sendo **`2,08%` (`0,59 ms/quadro`) puro `operator new` / `RtlAllocateHeap`** no `std::deque<std::function<void()>>`
     das callbacks de query!
   - **Solução:** substituir `std::function<void()>` no streamer de queries por uma `struct` de tamanho fixo sem
     alocação dinâmica (como `3965ffbd` do Fritchii).
2. **Decodificação e montagem de tabelas compactas de textura em `R` (`DecodeTableElements` 4,30% + `CompactTextureTable::Build` 2,62% + `PushImageDescriptors` 5,91% + `FillImageViews` 5,28% = `18,1%` de `R` = `5,14 ms/quadro`):**
   - **Evidência (perfil de CPU de `R`):** 30% de todo o trabalho útil de `R` é reconstruir a `CompactTextureTable` e
     resolver `VisitImageView` a cada draw com `SimpleStorageSpec`, mesmo quando `CaptureHandles` viu exatamente os
     mesmos handles e `bank_generation` não mudou (`DP0` mediu **54% a 70% de repetição** na sacada!).
   - **Solução (`TC-M1` exato sob `bank_generation`):** memorizar a tabela compacta decodificada e as `ImageViewId`
     resolvidas por pipeline quando os bytes de `CaptureHandles` e `bank_generation` forem idênticos, mantendo o toque
     no LRU e a checagem de `CpuModified`.
3. **Postar `DispatchCompute` para `R` (`FRITCHII_ONEF_OP_DISPATCH`):**
   - Tira os `5,22%` de `DispatchCompute` (`~1,9 ms/quadro`) de `E` (deixando em `E` só o lado dos buffers do compute e
     movendo ` image views + descriptors + vkCmdDispatch` para `R`).

---

## 5. Resumo Comparativo: Onde Estamos vs. Fritchii v6.2 (Mesma Máquina) (CP-4)

| Métrica na Sacada do Ocarina | Vibeden `970b7807` (15/11) | Vibeden `824fb44e` Base+`pin` | Vibeden `824fb44e` Combo (`E+R`) | Fritchii v6.2 `ONEF=0` (sem `R`) | Fritchii v6.2 `ONEF=1` (com `R`) | Onde está a diferença para a referência? |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| **FPS / Tempo de Quadro** | 21,5–22 FPS (45,7–46,4 ms) | **22,6–24 FPS (43,0–44,2 ms)** | 20–21,3 FPS (46,9–49,0 ms) | **41 FPS (24,4 ms)** | **55 FPS (18,7 ms)** | Base perde ~19 ms para `ONEF=0`; Combo perde ~28 ms para `ONEF=1` |
| **`gpu_written_lists=cut` (folhagem)** | `off` (sem folhagem!) | **`cut` (com folhagem)** | **`cut` (com folhagem)** | `on` (`LIST_WAIT_SKIP=1`) | `on` (`LIST_WAIT_SKIP=1`) | Nosso `LW-2` cai em fallback em 47–63% das páginas por escrita de CPU (`+3,5 ms/f`) |
| **Drenos/esperas de `F` por segundo** | 29.275/s (`30,6 ms/f`) | **2.778/s (`15,3 ms/f`)** | **2.614/s (`17,7 ms/f`)** | ~600/s (`~4,5 ms/f`) | ~450/s (`~3,5 ms/f`) | Faltam os `1.482/s` acquires de `3D report` + `1.052/s` polls sem válvula + `LW-2b` (`Gargalo 1`) |
| **Paradas `E → R` (`Park`) por segundo** | — | — | **4.863/s (`6,43 ms/f`)** | — | **< 300/s (`< 0,5 ms/f`)** | No Fritchii `CARRY_OPS=1`, `POST_IDLE=2`, `UNLEND=55` (inclui Mesh) e `OP_DISPATCH=7` (`Gargalo 2`) |
| **Pacotes postados `E → R` por segundo** | — | — | **172.503/s** (~3 por draw!) | — | **~65.000/s** (~1 por draw!) | Nós postamos `Reset` e `Report` como pacotes separados com `Fill` completo (`Gargalo 2.1 / 3.1`) |
| **Trabalho de `E` por quadro** | 37,5 ms | **33,4 ms** | **26,8 ms** (+ 6,4 ms `Park`) | **23,0 ms** | **16,3 ms** | Faltam `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `BC-U2` (`UBO_KEEP`) e `KEY_KEEP` (`Gargalo 3`) |
| **Trabalho de `R` por quadro** | — | — | **17,0 ms** | — | **16,7 ms** | **Já temos o mesmo custo de `R` do Fritchii v6.2 (`17,0 vs 16,7 ms`)!** O nosso `R` já é rápido; ele só fica parado esperando `E`! |

> **Conclusão mais importante da tabela acima (verificada e medida):**
> Olhe para a última linha: **a nossa thread `R` (`GPURender`) já executa todo o seu trabalho do quadro em `17,0 ms` —
> exatamente os `16,7 ms` do Fritchii v6.2 a 55 FPS!**
> Nós **não** estamos a 21 FPS no Combo porque `R` é lenta; estamos a 21 FPS porque:
> 1. `E` ainda gasta **26,8 ms** de trabalho próprio + **6,4 ms** estacionado em `Park` esperando `R` a cada 12 draws (**33,2 ms** no total); e
> 2. `F` ainda drena `E` **122 vezes por quadro** e espera downloads de páginas de lista sujas pela CPU, deixando `E` sem comandos por **12,1 ms/quadro**!
> Soma: $33,2\text{ ms} + 12,1\text{ ms} + \text{handoffs} \approx 46,9\text{ a }49,0\text{ ms}$ (**20–21,3 FPS**)!

---

## 6. Protocolo Anti-Ciclo ("Circuit Breaker") e Ordem de Execução (CP-5)

Para nunca mais repetirmos uma semana de commits que movem 1–2 FPS:

1. **Regra 1 — Proibido tocar em thread fora do caminho crítico:**
   - `CPUCore_0..5` (0,0 ms de espera da Frente), `VulkanWorker` (27,5% de 1 núcleo) e os sítios de `CatchUpRender` já
     zerados (`memory invalidate` 0,0 ms/s, `memory flush` 0,4 ms/s, `blit or copy` 0,4 ms/s, `stream guard` 0,1 ms/s)
     estão **fechados**. Nenhuma linha de código ou rodada será gasta neles.
2. **Regra 2 — `render_thread=on` só é julgado pelo binômio `(Trabalho_E + Park_E)`:**
   - Nenhum lote do Combo vai para medição no Windows se não atacar diretamente os **3 maiores números de `L4-0` /
     perfil de `E`**:
     - `query` + `packet slot` + `draw slot` (`73,8 ms/s` de `Park` + `3,4 ms/f` de `Fill`/`ApplyViewUpdate`);
     - `wait for idle` (`31,6 ms/s` de `Park`);
     - `parked for lent body` / Mesh (`30,2 ms/s` de `Park`) + `CatchUpRender` redundante em `AccelerateInlineToMemory` (`1,70 ms/f`).
3. **Regra 3 — Ordem estrita dos 3 Lotes de Desbloqueio do Caminho Crítico (cada um com meta > 4 ms/quadro):**
   - **Bloco Crítico 1 (Desbloqueio de `E ↔ R` — Alvo: cortar `Park` de `138 ms/s → < 20 ms/s` e imposto de pacotes de `E` em `-4,5 ms/f`):**
     1. **`PD2-SYNC-DIRTY` (localizada/contrato curto):** `CatchUpRender` quando `render_thread->CaughtUp()` não chama `SyncViewEngine()` nem `SamplesPressure()` se nenhum pacote foi postado e nenhum registrador/flag do `view_engine` mudou desde o último sync (**−1,5 ms/quadro em `E`**).
     2. **`PD2-RT-MEMO` (localizada):** `PostedDraws::NoteRenderTargets` memoriza as 9 faixas traduzidas dos RTs enquanto a flag dirty `RenderTargets` e `map_generation` não mudarem (**−1,1 ms/quadro em `E`**).
     3. **`PD2-CARRY` (contrato, porte próprio de `FRITCHII_ONEF_CARRY_OPS`):** `CounterReset` e `CounterReport` (`SamplesPassed`) deixam de ser pacotes avulsos com `RenderViewState::Fill` e passam a viajar como trailer (`carried_ops`, até 4 por slot) no próximo pacote postado (ou no `StoreConsumed` / `CatchUpRender`), reduzindo os pacotes do anel de `172.500/s` para `~61.000/s` e zerando `packet slot` / `draw slot` (`32,3 ms/s` de `Park`) + `110.000/s` chamadas a `Fill`/`ApplyViewUpdate` (**−2,8 ms/quadro em `E` e `R`**).
   - **Bloco Crítico 2 (Fim das paradas de `WaitForIdle` e `Mesh` em `E → R` — Alvo: `-2,9 ms/f` de `Park` + sobreposição real `E ‖ R`):**
     1. **`PD2-WFI` (contrato):** postar `WaitForIdle` (`1.724/s`, `31,6 ms/s` de `Park`) com os buffers de `SyncWrites` obtidos em `E`.
     2. **`RT-M1` (contrato):** postar `DrawMesh` (`1.406/s`, `30,2 ms/s` de `Park`) pelo `TryPostDraw`.
   - **Bloco Crítico 3 (Desbloqueio de `F ↔ E` e `UBO_KEEP` — Alvo: ganhar na Base+`pin` e no Combo juntos, `-6 a -9 ms/f`):**
     1. **`LW-2b` (contrato):** escrita de CPU (`MutationKind::Cpu`) não invalida a cópia do produtor para as palavras que continuam pertencendo à GPU (`gpu_written_words`), cortando as `1.572–1.885 páginas/s` de fallback para `DownloadMemory` + `Finish()` (**−2,5 a −3,5 ms/quadro**).
     2. **`C3-E4` (contrato):** publicar o payload dos reports 3D na tabela `published_releases` e reativar a válvula de poll de 1 ms **apenas para `AcquireGreaterOrEqual`** (onde a monotonia `decreased == 0` está provada), cortando os `1.052 polls/s` e os `1.482 drenos/s` de `3D report` (**−3,0 a −4,5 ms/quadro**).
     3. **`BC-U2` (contrato):** memo de stream de UBO por slot `(stage, index)` validado por soma de gerações de escrita (`dirty_gen_sum` cobrindo CPU + inline + upload), sem ler memória do jogo e sem tabela de 2,46 MiB (**−2,0 a −2,5 ms/quadro**).

---

## 7. Auditoria Crítica do Desenho do Bloco Crítico 1 (`32.60`, `32.62`, `32.64` → Corrigido em `draw-path-plan.md` 32.65) (CP-6)

A pedido do usuário, o desenho inicial do **Bloco Crítico 1** (`draw-path-plan.md` `32.60`, `32.62`, `32.64`), elaborado por um modelo mais barato, foi auditado linha a linha contra o código real (`vk_rasterizer.cpp`, `vk_query_cache.cpp`, `query_cache.h`, `sample_segments.h`, `render_view.h`, `gpu_split.cpp`, `xFritchx/one_follower.cpp`) e contra os números medidos no log `103343` e no perfil `824fb44e-combo-sem-stats.json.gz`.

Foram encontradas **cinco armadilhas (`BC1-TRAP-1` a `BC1-TRAP-5`)** que fariam o Bloco Crítico 1 **cair exatamente no mesmo erro estudado nas seções 1–4 deste documento** (cortar trabalho de um lado e devolvê-lo em pacotes avulsos, chamadas reentrantes ou estouros falsos de orçamento):

### 7.1 `BC1-TRAP-1` (`PD2-CARRY`): O gancho em `GpuSplit::StoreConsumed` emitiria ~30.000 pacotes `CarriedOnly`/s

- **O que `32.60`/`32.62` propunham:** colocar `FlushCarriedBeforeConsumed()` em **toda** chamada de `GpuSplit::StoreConsumed(u64 position)` (`gpu_split.cpp:292`).
- **Por que isso devolveria o ganho de `PD2-CARRY` (medido em `103343`):**
  - Em `103343`, a Frente publica **`38.907 lotes/s`** (`124,2` palavras por lote).
  - `GpuSplit::BackLoopImpl` (`gpu_split.cpp:723, 727`) chama `StoreConsumed(read_position)` ao final de **cada** lote publicado e a cada `4.096` palavras.
  - Como `E` processa `109.805` `CounterReset` + `CounterReport` por segundo e `R` está ocupado na maior parte do quadro, quase todo `StoreConsumed` encontraria `pending_carried` não-vazio (1 ou 2 ops recém-aceitas após o último draw do lote de 124 palavras) e `!render_thread->CaughtUp()`.
  - Pelo desenho de `32.62` (`BC1-D1`), cada um desses `StoreConsumed` emitiria um pacote **`PacketKind::CarriedOnly` avulso** (~20.000 a 35.000 vezes/s) — **devolvendo ao anel de 64 slots os pacotes avulsos que `PD2-CARRY` existe para eliminar**!
- **Por que o Fritchii fazia `FlushCarried()` em `StoreConsumed` e por que isso NÃO se aplica ao Vibeden (`xFritchx/src/video_core/one_follower.cpp:458-469, 4510`):**
  - No Fritchii, `FRITCHII_ONEF_WAITS_E=1` faz a Frente esperar apenas a posição de `E` + a marca `guest_write_op` (que só é atualizada quando a op carregada é enviada para `R` em `CarriedSent`).
  - **No Vibeden (`gpu_split.cpp:345, 372, 412`), não temos `WAITS_E`:**
    1. Toda espera da Frente (`GpuSplit::Drain`, `WaitUntil`, `WaitListCutSlow`) espera primeiro `consumed >= target` e **imediatamente depois** chama `RenderThread::WaitForRenderAtDrain()` (`front_drain_hook`).
    2. Os únicos reports aceitos em `pending_carried` são `ZPassPixelCount64` (`PostsQuery`, `render_view.h:932`), que **não** alimentam `AcquireAnswer` (`PublishLandedReport` só é chamado por `Payload` em `PublishEarly`, `query_cache.h:366-378`; `Samples` só escreve na memória do jogo no `Pop` da thread de fence).
    3. Em `MacroReadMd` (`maxwell_3d.cpp:1331`), a página do report já foi marcada em `posted_draws->marks.MarkQuery` no momento do aceite em `E` (`vk_rasterizer.cpp:1953`).
- **Solução fechada em `draw-path-plan.md` 32.65:**
  - **Zero flush em `StoreConsumed` comuns!** `FlushCarriedOnBack()` só é chamado por `E` em dois momentos:
    1. Quando o anel de comandos de `E` **esvazia** (`available == read_position` no topo de `GpuSplit::BackLoopImpl`, `gpu_split.cpp:638`, antes do spin de ociosidade);
    2. Em `StoreConsumed` **exclusivamente quando a Frente está esperando** (`front_waiting.load(seq_cst) || front_asks_carried.load(acquire)`), em conjunto com `WaitForRenderAtDrain()` verificando `has_pending_carried` após `WaitForAllPosted()`.
  - Assim, lotes consecutivos quando `E` ainda tem trabalho no anel nunca quebram o lote de `pending_carried`, reduzindo `CarriedOnly` de ~30.000/s para < 500/s.

### 7.2 `BC1-TRAP-2` (`PD2-CARRY` + `BC1-B2`): `DrainCarriedOnEngine()` reentrando em `CatchUpRender(SignalFence)` dispararia `SyncViewEngine()` a cada `CounterReport` drenado

- **O que `32.63` e `32.64` viram e o que deixaram passar:**
  - `32.63` notou que `DrainCarriedOnEngine()` chama `query_cache.CounterReportAt` → `impl->rasterizer.SyncOperation(...)` (`query_cache.h:385`) → `RasterizerVulkan::SyncOperation` (`vk_rasterizer.cpp:3419`) → `CatchUpRender(CatchUpSite::SignalFence)`.
  - `32.64` colocou `if (draining_carried) return;` apenas dentro de `DrainCarriedOnEngine()`.
  - **O furo (`vk_rasterizer.cpp:1339-1351`):** quando `CatchUpRender(SignalFence)` é chamado de dentro de `DrainCarriedOnEngine()`, mesmo que `DrainCarriedOnEngine()` retorne cedo na reentrada, **o `CatchUpRender(SignalFence)` interno continua executando as linhas `1340–1351`**: chama `SyncViewEngine()`, `samples_budget.MarkCaughtUp()`, `TakeNativeFailures()` e `capped_ticks.Advance()` **para cada `CounterReport` drenado**!
  - **Pior ainda:** quando `DrainCarriedOnEngine()` é chamado de `GateOnEngine` (`:1412`) ou de `GuardStreamWrite` (`:1506, :1514`) — dois sítios que esperam `R` **sem querer fazer `SyncViewEngine()`** —, a chamada interna `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)` forçaria uma execução completa de `SyncViewEngine()` (`Fill` + `Pack` + `ApplyViewUpdate`) dentro de `GuardStreamWrite` e `GateOnEngine`!
- **Solução fechada em `draw-path-plan.md` 32.65:**
  - Além de `CarriedQueue::Drain` retirar toda a fila para uma cópia local antes de executar a 1ª op e levantar `draining_carried = true` (`BC1-B2`), **`CatchUpRender` verifica `if (render_thread_on && posted_draws->draining_carried)` no topo (logo após `if (!render_thread->OnLender())`), incrementa `RV::checks.carried_drain_reentries` e retorna imediatamente!** Como `R` já está 100% em dia e parado durante qualquer `DrainCarriedOnEngine()`, o `CatchUpRender(SignalFence)` interno não tem nada a fazer.

### 7.3 `BC1-TRAP-3` (`PD2-SYNC-DIRTY`): `RefreshIfCaughtUp` chamando `SamplesPressure(true)` em toda operação com `R` em dia queimaria CPU de `E`

- **O que `32.60`/`32.62` propunham:** em todo `TryReserveDraw`, `TryReserveClear`, `TryReserveReset` e `TryReserveQuery` (`172.000/s`), se `valid && !HasUnplayedWork()`, chamar `Refresh(pressure(true))`.
- **Por que isso é uma armadilha:** `R` fica `63,4%` do tempo ocioso (`103343`). Sempre que `R` terminar um draw antes de `E` postar o próximo, `!HasUnplayedWork()` será `true` e `E` chamará `SamplesPressure(true)` — que roda `ledger.Retire()`, varre os reports do tail deduplicando regiões e copia `sizeof(SamplesPressure) > 1 KiB` por valor — mesmo quando `E` acabou de refrescar 1 draw atrás e ainda tem `60` pacotes, `250` slices, `250` reports e `500` bank_slots de folga!
- **Solução fechada em `draw-path-plan.md` 32.65:**
  - `SamplesPostBudget` **só** chama `pressure(true)` com `caught_up == true` quando:
    1. **`needs_refresh == true`** (acabou de sair de um `CatchUpRender` ou `DrainCarriedOnEngine`, então o `ledger` mudou em `E`); **OU**
    2. **Sob demanda na baixa / cruzamento:** a reserva atual **falharia** com a folga local atual (`room.packets <= Margin`, `room.slices <= Margin`, `room.reports <= Margin` ou `room.bank_slots <= Margin`) **ou**, em `TryReserveQuery`, o report atual **gastaria um pacote** (`!room.regions_known || room.regions_overflow || MayCross(address, width)`).
  - **Prova de exatidão:** enquanto `needs_refresh == false`, `E` não tocou no `ledger` diretamente e `TryReserve*` descontou o pior caso em `room` e adicionou cada report ao superconjunto `room.regions`. As únicas ações de `R` em background são `Retire()` (que só *aumenta* `packets` e `bank_slots`) ou selo por cruzamento (já pago por `--room.packets`, que só *esvazia* o tail real, aumentando `slices` e `reports` e reduzindo as regiões reais a um subconjunto do superconjunto). Logo, `room` é um limite inferior estrito sem chamar `SamplesPressure(true)` a cada draw!

### 7.4 `BC1-TRAP-4` (`PD2-SYNC-DIRTY` + `PD2-CARRY`): Por que `query` foi o maior sítio de `Park` em `103343` (`42,2 ms/s`, `951/s`) e `ResetCounter` queimou `2,60%` de `E`?

- **Diagnóstico cruzado do log `103343` com o perfil `824fb44e-combo-sem-stats.json.gz`:**
  - Em `103343`, `E caught R up by entry: query 951/s` (`42,2 ms/s` de espera `Park` de `E` por `R`), com `run on E for samples room 796/s` e `samples seals in a posted packet: cross 0/s`.
  - Na árvore de chamadas de `GPUBack` do perfil `824fb44e-combo-sem-stats.json.gz`:
    - **`RasterizerVulkan::ResetCounter` → `CatchUpRender(Query)` → `Park`: `2,60%` de `GPUBack` (~600/s dos 796/s)!**
    - **`Puller::PublishRelease` → `QueryAtDevice(Payload)` → `CatchUpRender(Query)` → `Park`: `1,44%` de `GPUBack` (~155/s: `951 - 796 = 155/s`)!**
    - **`Maxwell3D::ProcessQueryGet` → `Query` → `CatchUpRender(Query)`: `~0,28%` (~195/s dos 796/s)!**
  - **Por que `TryReserveReset` e `TryReserveQuery` recusaram `796 vezes/s` por falta de `samples room` se nenhum report cruzou (`cross 0/s`)?**
    1. **Causa 4A (`L4-D14`):** todo `TryReserveDraw` ou `TryReserveReset` que via `R` em dia chamava `Refresh(pressure(false))`, **apagando `room.regions_known = false`**! No instante seguinte, com `R` executando o draw (`caught_up == false`), todos os `TryReserveQuery` viam `regions_known == false` e gastavam `--room.packets` (1 pacote por report, esgotando 62 pacotes a cada ~1,1 ms!). Corrigido por `with_regions = true` + `BC1-TRAP-3`.
    2. **Causa 4B (`room.slices` esgotando a cada 254 draws+resets enquanto o `Ledger` real descarta ou ignora resets!):**
       - No Ocarina (`103343`), há `59.765 draws/s` e `54.704 resets/s` (`114.469/s`).
       - `SamplesPostBudget` descontava `--room.slices` em **todo** draw e em **todo** reset, esgotando `254` slices ~450 vezes/s quando `R` estava atrasado!
       - Mas, no `Ledger` real (`sample_segments.h:411-419`), `ResetTail` **não** gasta slice quando:
         - **`!ledger.TailHasReport()` (`ResetOutcome::Discard`):** `ledger.Reset()` **descarta o tail e zera `slices = 0`**!
         - **`ledger.LastStepIsZeroing()` (`ResetOutcome::AlreadyZero`):** o último passo já é um zeroing, então `ResetTail` é **no-op e não incrementa `slices`**!
- **Solução fechada em `draw-path-plan.md` 32.65 (`BC1-TRAP-4`):**
  - `SamplesPressure` carrega dois `bool` que o `Ledger` já tem em $O(1)$: `tail_has_report` (`ledger.TailHasReport()`) e `last_is_zeroing` (`ledger.LastStepIsZeroing()`).
  - Em `SamplesPostBudget`:
    - `TryReserveStep()` (draw/clear) seta `room.last_is_zeroing = false`.
    - `TryReserveQuery()` seta `room.tail_has_report = true; room.last_is_zeroing = false;`.
    - `TryReserveReset()`:
      - Se `!room.tail_has_report` (invariante: `room.tail_has_report` é superconjunto de `ledger.TailHasReport()`, logo `!room.tail_has_report` implica matematicamente `!ledger.TailHasReport()` → `ResetOutcome::Discard`), **restaura `room.slices = MaxSlices`**, mantém `room.last_is_zeroing = false` e aceita sem gastar slice!
      - Se `room.last_is_zeroing` (invariante: `room.last_is_zeroing` implica matematicamente `ledger.LastStepIsZeroing()` → `ResetOutcome::AlreadyZero`), aceita sem gastar slice!
      - Caso contrário (`room.tail_has_report && !room.last_is_zeroing`), exige `room.slices > Margin`, faz `--room.slices` e seta `room.last_is_zeroing = true`.

### 7.5 `BC1-TRAP-5` (`PD2-SYNC-DIRTY`): `view_epoch` sem incremento duplicado no funil

- `view_epoch` em `Maxwell3D` existe exclusivamente para cobrir mutações fora de `written_words` lidas por `RenderViewState::Fill` (`BC1-D4`). Incrementá-lo uma vez na entrada de `CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite` e `NoteHleMacroFields` (sem duplicar dentro de `ProcessDirtyRegisters`, que já alimenta `written_words`) cobre 100% das mutações de `Maxwell3D` com 1 instrução não-atômica por entrada.

---


<!-- moved from docs/critical-path-study.md -->

## 8. Estudo 2 (2026-11-23): o quadro em passo travado e o que as referências fazem em cada parada (CP-7)

Feito pelo planejador depois que o lote XP falhou (`draw-path-plan.md` 32.145, 32.146). As seções 1 a 7 são o estudo de
2026-11-21 sobre `824fb44e`; o que delas caiu está em 8.8. Jogo: Ocarina, sacada, parado, `gpu_accuracy=Low`.

**Fontes.** Build `99a68c06`: logs com stats `095412` (Base) e `095246` (Combo), as seis partidas da Etapa 0, os perfis
de CPU sem stats `095547` (Base) e `100521` (Combo), os CSVs e as capturas do `CvTrace` (Combo, janela de 105 ms), tudo
em `docs/logs/2026-11-22-*/`; as medidas de ETL e do `idle` do Auditor Extra e as leituras de Argon e Astra em
`PlanoCompartilhado.md`; a captura do kernel `vibeden_2026-11-22_123722` (Combo, 1,67 s, 37 quadros; o zip está com o
usuário), relida aqui com `tools/etl-ledger`, e os pontos de espera nomeados pelo usuário com o PDB. Código: o nosso no topo do `dev` e `xLichx` `1d471c6`, lidos por três subagentes e conferidos
pelo planejador nas linhas citadas em 8.4. **Grau:** os números por quadro são medidos, uma partida por braço, mediana
das seis últimas janelas de 4 s, divididos pelo FPS da janela; o que é hipótese está dito.

### 8.1 A conta do quadro (medido)

| Por quadro | Base, com stats (37,3 ms) | Base, sem stats (36,1 ms) |
| --- | ---: | ---: |
| Trás (E): trabalho | 29,1 ms "ocupada" | 23,3 ms em `Execute` (perfil) |
| E: sem trabalhar | 8,2 ms (5,8 dormindo, 2,4 em giro; 879 paradas) | 9,0 ms fora da CPU e 3,2 ms em giro |
| Frente (F): parada em dreno, esperando o E | 16,0 ms em 121 drenos | (4,5 ms só de giro visível no perfil) |
| F: parada na espera forçada de fence | 5,0 ms em 7,1 esperas de 0,69 ms | — |
| F: listas escritas pela GPU | 2,8 ms | — |
| F: esperando o jogo | 0,0 ms | — |

- **Reproduzido numa segunda partida** (`220158`, `fa696baa`, Base com `keep`, 40,4 ms com stats): 118 drenos e 18,9 ms
  de F parada por quadro, fence 4,9 ms em 7,3 esperas, E parado 8,3 ms, 122 acquires. A conta é a mesma.
- **A F nunca espera o jogo.** O quadro é o caminho da F: trabalho, mais esperas pelo E, mais esperas pela GPU.
- **O trabalho do E já é o quadro das referências de uma thread de trás.** Fritchii com o render thread desligado: 41
  FPS, 23,0 ms de trás num quadro de 24,4 ms (Extra, `PlanoCompartilhado.md`). Lichii: 43 FPS. Aqui: 23,3 ms de
  trabalho num quadro de 36,1 ms. **A distância é tempo sem trabalhar, não trabalho.**
- **Tetos da Etapa 0 (com stats):** sem gravar draws, 26,7 ms (E 14,8; a F sozinha ocupa 22,9); sem draws nem
  dispatches, 18,5 ms (F 16,2). Com o E de graça o quadro ainda seria ~22 ms: trabalho da F 14,4, fence 5,0, listas 2,7.
- **Combo (`095246`, 41,8 ms com stats):** E dormindo 8,7 ms; F em dreno 16,5 ms, em fence 5,3 ms, **em listas 5,3 ms**.
  As capturas confirmam as listas: na janela de 105 ms a F tem três blocos de E/S de 8 a 9 ms, um por quadro, em
  `WaitSubmittedListCopyTick` (`anexo-cv-18112-wait-list-copy-9ms.png`); na captura inteira são 1,45 s em 10,56 s,
  5,3 ms por quadro.

**Conferido no kernel** (ETL do Combo, 37 quadros de 45,2 ms com o profiler; trocas de contexto e quem acordou quem):

| Por quadro | ms |
| --- | ---: |
| E dormindo, acordado pela F | 11,55 |
| … enquanto a F esperava a thread de fences (a espera forçada: 5,0 por quadro, mediana 1,04 ms) | 5,62 |
| … enquanto a F esperava uma interrupção (espera no driver; 0,8 por quadro acima de 2,2 ms, até 9 ms) | 3,93 |
| … enquanto a F estava na CPU | 1,04 |
| F dormindo, acordada pelo E (drenos) | 10,51, com o E na CPU em 9,70 |
| F e E fora da CPU ao mesmo tempo | 11,30 |

- **No Combo, 83% da fome do E é a F presa na GPU:** fence forçado e espera no driver. Um quarto do quadro passa com as
  duas threads dormindo. Bate com o que o Extra leu da mesma captura (11,4; 6,0; 6,7 ms).
- **O dreno em si não é tempo morto:** em 92% dele o E está trabalhando. Ele custa pelo passo travado (giro do E:
  3,2 a 3,6 ms no perfil), não pela espera da F.
- **Pontos de espera nomeados com o PDB de `99a68c06` (usuário):** dreno em `GpuSplit::WaitForPosition`
  (`gpu_split.cpp:391`) chamado de `ProcessSemaphoreTriggerMethod` (`puller.cpp:545`), `CanResumeNativeAcquire` (`:431`) e
  `ProcessGpuWrittenEntry` (`dma_pusher.cpp:510`); espera forçada em `SignalFence` (`fence_manager.h:183`) vindo de
  `ForceFencesForAcquire` (`puller.cpp:277`, chamado em `:592`); corte de lista em `WaitListCutSlow` (`gpu_split.cpp:422`);
  o E no laço (`gpu_split.cpp:645`, `:688`) e em `Channel<64>::Park` (`render_thread.h:511`). A espera longa no driver
  não está nessa lista: pela pilha do `CvTrace` é `WaitSubmittedListCopyTick` (hipótese para o ETL).
- **Não conferido no kernel:** a Base. A captura da Base que o Extra leu não foi relida nesta sessão.

### 8.2 O caminho quente (medido, perfis sem stats, ms por quadro)

| Thread | Na CPU | Onde |
| --- | ---: | --- |
| E, Base | 27,1 | giro do laço 3,2; `Execute` 23,3: `Maxwell3D` 17,9 (`ProcessDraw` 13,8, dos quais `ConfigureSplitImpl` 10,8), compute 2,8 (`DispatchCompute` 1,6), reports 1,0 |
| F, Base | 18,1 | giro em `WaitForPosition` 4,5; `DmaPusher::Step` ~8; macros JIT e `FrontWrite` 4,7 |
| VulkanWorker, Base | 12,0 | driver; serial até o present |
| E, Combo | 27,2 | giro 3,6; `TryPostDraw` 10,9; compute 4,0 |
| R, Combo | 21,1 | giro 10,3; `PlayDraw` 9,3 |

O caminho quente do E é o draw (59% do trabalho), como já se sabia. Não é ele que explica os 12 ms de distância.

### 8.3 Por que o E fica sem trabalhar: passo travado

O jogo faz **120 acquires de semáforo por quadro**. Em 44 a F responde sozinha. Nos outros ela para:

| Por quadro (Base) | Quantos | Por que a F para |
| --- | ---: | --- |
| "maior ou igual" sobre liberação de compute ainda na fila do E | 51 | a F não anota liberação de QMD disparado por sinal (PCAS) |
| "igual" com o alvo já publicado pelo E | 15 | regra `C3-E1-B1`: publicado não responde igualdade |
| "igual" ainda não publicado, e outros | 7 | espera legítima |
| rechecagem de canal suspenso | 33 | toda rechecagem de igualdade drena (`OnPoll`) |
| corte de lista | 9 | leitura de volta da lista escrita pela GPU |

A F é duas vezes mais rápida que o E e nunca abre vantagem: para a cada 0,3 ms. O quadro vira a soma dos trechos em
vez do máximo das duas threads. E 7 vezes por quadro as duas param juntas 0,69 ms na espera forçada de fence, que
não atende acquire nenhum (`ready after releasing fences 0/s`): serve só para entregar downloads ao jogo.

### 8.4 O que o Lichii faz em cada parada (verificado)

| Parada | Aqui | `xLichx` `1d471c6` |
| --- | --- | --- |
| Espera forçada no acquire não atendido | `FenceManager::WaitPendingFences` chama `SignalFence(func, true)`: o aviso entra atrás de todos os fences e a F espera a fila inteira (`fence_manager.h`; commit `3599d2e7`) | abaixo de `High` o aviso roda na hora: fence vazio pulado ou `if (!delay_fence) func()` (`fence_manager.h:105`, `:136-138`, `:163-184`). **A F não espera a GPU** |
| Quem garante a ordem entre download e liberação | a própria espera forçada; a liberação marcada como fence roda na hora (`SignalFenceCoalesced`, `query_cache.h` `is_synced`) | a liberação marcada como fence **sempre** vai atrás de um fence próprio, em fila (`query_cache.h:399-402`, `fence_manager.h:89-97`) |
| Canal suspenso | sem aviso: `sleep_for(1 ms)` com a fila vazia (`gpu_thread.cpp`, laço da F) | evento: latch na escrita acorda a F; sondagem de 20 µs por 500 µs, depois sono de 500 µs (`gpu_thread.cpp:102-178`; `nx2.h:485-503`, `:654-672`) |
| "maior ou igual" sobre QMD | sem nota para QMD por sinal (`kepler_compute.cpp`, 0xae a 0xb0 vão direto ao anel; `puller.cpp:647-648`) | a F roda o escalonador de QMD numa tabela própria e anota o valor ao enviar (`front_qmd.h`; `puller.cpp:131-175`, `MetByQueued`) |
| Report 3D e semáforo de cópia | sem nota (`ClassifyReportQuery` e `NoteUnknown` sem chamador) | anotados ao enviar (`maxwell_3d.cpp:1760-1786`, `dma_pusher.cpp:1106-1125`) |
| Igualdade | drena; na rechecagem, a cada volta | drena também (`puller.cpp:135-138`); a espera é pelo latch |
| Lista escrita pela GPU | lê de volta (corte, `Finish`, cópia) | marcadores e despacho indireto (`nx2_list_indirect.h`) |

### 8.5 Por que os experimentos anteriores falharam

- **`native_acquire_fences=idle` (V1):** ganho real (Base 36,1 → 32,6 ms; Combo 39,6 → 34,1 a 34,7 ms; Extra), imagem
  quebrada. Tira a espera sem pôr a liberação atrás do fence: o jogo lê o download cedo.
- **XP-2 `direct`:** +15 ms e geometria sumindo. Verificado: sem dreno, o canal suspenso cai no `sleep_for(1 ms)` da F,
  7 vezes por quadro. Hipótese para a imagem: a leitura direta valia também para igualdade, que a referência nunca
  responde por leitura.
- **XP-1 `posted`:** adiava a liberação só com download pendente, sem fence próprio, e o pouso na thread de fences não
  publicava. Travou. Causa não fechada; compatível com o estado final: report adiado descartado em silêncio em
  `QueryPublication::FinishReport` (`Invalidated` ou `Suppressed`), o que fere `AGENTS.md` 5.1.
- **Em comum:** cada um portou uma peça. Na referência as quatro primeiras linhas de 8.4 são um mecanismo só.
- **Erro de processo:** o latch (Argon, `C3-Latch`) e a entrega sem espera (Extra, item 1) estavam pedidos desde
  2026-11-22 e entraram num desenho grande que parou em revisão (32.116, 32.117).

### 8.6 Plano (ordem por teto medido; previsões são hipótese)

| Passo | O quê | Teto ou evidência | Previsto | Derruba |
| --- | --- | --- | --- | --- |
| SL-0 | build PGO do MSVC, sem código (`tools/windows/`) | nunca medido; pedido do Extra | −1,5 a −3 ms no trabalho do E | ganho abaixo de 1 ms |
| SL-1 | F acordada por evento em vez de `sleep_for(1 ms)` | pré-requisito; hoje 0,03 ms por quadro | ~0 sozinho | — |
| SL-2 | liberação marcada como fence atrás de fence próprio, e acquire sem espera forçada (as duas primeiras linhas de 8.4 juntas) | `idle`: 3,5 ms Base, 5 ms Combo, medido | Base 36,1 → 32 a 33 ms | brilho ou vegetação; menos de 2,5 ms |
| SL-3 | latch para canal suspenso (rechecagem sem dreno) e igualdade respondida por publicado igual à memória | 33 + 15 drenos, 7,5 ms de F | Base −1 a −2 ms; Combo mais | canal preso (alarme de 2 s) |
| SL-4 | notas da F para QMD por sinal, report 3D e cópia | 51 drenos, 7,3 ms de F | Base −1 a −2 ms; Combo mais | `acquire_answer=verify` com erro |
| SL-5 | listas sem leitura de volta | Combo: 3,9 ms de tempo morto no kernel (5,3 ms de F nas stats); Base 2,8 ms e `Finish` 1,1 ms no E | Combo −3 a −5 ms | imagem; `gpu_list_reads=verify` |
| SL-6 | trabalho do E: resto da camada 2 e equilíbrio entre E e R (o reaproveitamento de draw caiu: 0,0% de repetição, `draw-path-plan.md` 32.148) | E 23,3 ms; Fritchii E 16,7 e R 16,6 | Combo rumo a 20 ms | — |

- **Base:** 36,1 → ~28 ms (35 a 36 FPS) com SL-2 a SL-5; o limite passa a ser o trabalho do E (23,3 ms, 41 a 43 FPS,
  o que as referências fazem com uma thread de trás).
- **Combo (38,2 ms com a camada 2):** → ~24 a 26 ms com SL-2 a SL-5; 50 FPS pede o E em ~18 ms (SL-6).
- **Ordem pelo tempo morto do Combo no kernel:** fence 5,6 ms, driver e listas 3,9 ms, passo travado ~4 ms. O SL-5 é o
  maior porte (1.158 linhas na referência) e tem a divergência `094916` aberta; por isso vem depois do SL-3, que é pequeno.
- Cada passo atrás de política desligada por padrão (`AGENTS.md` 4.1), um por build quando der, com "previsto X,
  medido Y" depois da partida.

### 8.7 Onde este estudo pode estar errado

- Uma partida por número; stats inflam o E em ~6 ms; o `CvTrace` e o ETL são do mesmo dia, janelas curtas.
- Os 43 FPS do Lichii e os 41 do Fritchii sem render thread são relatos de partidas do usuário e do Extra, não medidos
  nesta sessão; a configuração de fence deles não foi conferida (abaixo de `High` o Lichii não espera; em `High`, espera).
- **`uniform_stream_reuse=keep` foi isolado depois** (`draw-path-plan.md` 32.148): sem stats, 37,2 ms com e 36,9 ms sem.
  Sem ganho demonstrado; o +2,5 ms de `220158` era custo da estatística.
- O `idle` é teto: com a liberação atrás do fence o jogo espera onde precisa, e parte dos 3,5 ms pode voltar.
- A leitura do gargalo já mudou cinco vezes nesta semana. O que derruba esta: SL-2 com a imagem certa ganhar menos de
  2,5 ms nos dois braços.

### 8.8 Retirado

- **As previsões de 8.6 (medido em 2026-11-23, `draw-path-plan.md` 32.156):** com SL-1 a SL-5 ligados a Base ficou em 34,7
  a 36,0 ms contra 36,2 a 37,7 ms do controle, e o Combo em 37,2 contra 37,4 ms. Os travamentos foram corrigidos e a
  imagem está certa, mas o ganho previsto (Base ~28 ms, Combo 24 a 26 ms) não apareceu. O que o estudo mediu como tempo
  morto não voltou ao quadro quando a espera forçada saiu; o porquê não foi medido.

- Das seções 1 a 7: "na Base cortar trabalho do E quase não reduz o quadro" (reduz; Argon); as previsões de 42 a 48 e
  55 a 60 FPS; o Combo como braço principal antes de a Base esgotar.
- De `draw-path-plan.md` 32.116: o escalonador de QMD na F como último item condicional (1D). Vem depois do fence e do
  latch, não por último.
- Do planejador, dito ao usuário em 2026-11-23: "o QMD na F era o primeiro item". Na Base o quadro acompanha o E
  (Extra); a primeira alavanca é a espera de fence, como Extra e Argon já tinham dito.

<!-- moved from docs/critical-path-study.md -->

### 9.3 Hipóteses de partida (leitura preliminar do usuário, 2026-11-25, com o grau dado pelo planejador)

| # | Hipótese | O que já sustenta | O que pesa contra ou falta |
| --- | --- | --- | --- |
| H1 | A divisão trás/render está manca: a trás faz ~75% de cada draw e paga a entrega (handles, `Fill`, três tomadas da trava do cache de buffers em `TryPostDraw`, linhas 2135, 2192 e 2202 de `vk_rasterizer.cpp`) | verificado no código (as três tomadas); `TryPostDraw` 37,7% da trás na captura | a render fica 60% ociosa **e** a trás estaciona 8% esperando vaga no anel (marca d'água 63 de 64): a render não é folga uniforme, é rajada; falta o caminho crítico com trocas de contexto |
| H2 | Uma trava global do cache de buffers e árvores de intervalos estrangulam as threads (400 ms/s de espera em trava; `interval_set::subtract` 1,7% da trás) | medido (as esperas e o perfil) | as esperas `other` acompanham o ritmo do `idle`, não as armadilhas (32.185); **as leituras lentas do núcleo 0 são quase todas leitura de contador** (laço de espera do jogo, maior no controle): o núcleo 0 a 88% é espera do jogo, não trabalho, e não vira teto quando a GPU acelera |
| H3 | As cópias adiantadas (77 a 123 MiB/s) e os submits (~2.500/s contra ~1.150) são desperdício: `cpu_read_ranges` só cresce | medido nos logs; o crescimento sem fim é verificado no código (32.182) | o custo na trás e no worker ainda não foi separado no perfil |
| H4 | 16,6% da trás é giro ou espera (laço vazio 8,7%, estacionada no anel 8%), e a Frente espera a trás 29% (cortes de lista de draws de mesh, ~1.250/s) | medido na captura e nos logs | parte é efeito da trás saturada; o corte de lista de mesh pede draw indireto de mesh (32.181) |
| H5 | Ciclo de vida implícito: os três defeitos de 32.209 a 32.212 têm a mesma raiz (sem fases ordenadas de parada) | os três vistos em dump | a correção pontual de 32.210 e a do codador atual tratam sintomas; o contrato de parada em fases é desenho próprio |

**Ordem proposta:** H5 primeiro, como desenho curto do contrato de parada depois das correções pontuais (estabilidade);
depois as capturas de 9.1 decidem a ordem de H1, H3 e H4 pelo tamanho medido no caminho crítico; H2 só com evidência
nova. A limpeza das políticas decididas e a divisão dos três arquivos grandes vêm junto da promoção da base nova.

<!-- moved from docs/critical-path-study.md -->

### 10.5 Desenho (rascunho) de E1: ciclo de vida em quatro fases e poda de políticas (2026-11-26; sobre `f88febe`)

Classe: **contrato** (`AGENTS.md` 2 e 4.2 — teto de 1 desenho + 1 delta). Divide-se em **Parte A (ciclo de vida + registro de ganchos)** e **Parte B (poda das políticas decididas)**, entregues em commits independentes e compiláveis.

#### 10.5.1 Problema verificado no código (`f88febe`)
1. **Ordem invertida no encerramento (`src/core/core.cpp:485-542`):** `gpu_core->NotifyShutdown()` (`:497`) junta as threads `GPU` e `GPUBack` **antes** de `kernel.SuspendEmulation(true)` (`:502`) e `kernel.ShutdownCores()` (`:504`). Produtores (`CPUCore`, serviços HLE, áudio) seguem vivos sem frente nem trás, obrigando remendos reativos (`sync_ops.Stop()` em `src/video_core/gpu.cpp:408`).
2. **Thread `GPU` fecha o split com `session_end=false` (`src/video_core/gpu_thread.cpp:185`):** chama `split.Stop()` sem `true`, rodando `on_stop` e `TakeDrawThread()` (restaurando macros na frente) à toa no fim da sessão (`src/video_core/gpu_split.cpp:203-214`).
3. **`GPUFencingThread` e workers seguem vivos durante `~RasterizerVulkan` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:1091-1117`, `vk_rasterizer.h:399`):** `~RasterizerVulkan` chama `scheduler.WaitWorker(); scheduler.Finish();` antes de `fence_manager` (`GPUFencingThread`) ser parado (só para depois, na destruição implícita dos membros), enquanto `~GPU::Impl` (`src/video_core/gpu.cpp:124-127`) depende de `renderer.get_deleter()` + `release()` para não destruir `channels`/`shader_notify` antes do rasterizador (`32.209`).
4. **Quatro ganchos globais soltos + `RenderPages::session` (`src/video_core/render_thread.h:1003-1075`, `src/video_core/render_pages.h:238`, `vk_rasterizer.cpp:873-901, 1095-1108`):** `draw_thread_hook`, `stream_write_hook`, `front_drain_hook`, `flush_carried_hook` e `RenderPages::session` são globais `inline` armados/desarmados fora de qualquer máquina de estados; desarmá-los só no destrutor deixa janela de corrida se qualquer chamador ainda existir.
5. **Acúmulo de 45 políticas (`src/core/policy_registry.h:643-703`):** modos exatos já promovidos ao `main`, chaves de bissecção encerradas, experimentos rejeitados (`uniform_stream_reuse`, `release_landing=fenced`, `guest_memory_import`) e a thread morta `DrawSideWorker` (`draw_sides=parallel` + macro `DRAW_SIDE_BACK_ONLY` em todo acesso quente do scheduler/staging/allocator) poluem os caminhos quentes e multiplicam estados de shutdown.

#### 10.5.2 Parte A — Dono único, 4 fases e registro dos ganchos (`src/video_core/session_lifecycle.h`)
- **Novo header puro (testável na nuvem, sem Vulkan/Qt):** `VideoCommon::SessionLifecycle` + `VideoCommon::SessionHooks` em `src/video_core/session_lifecycle.h`.
- **Estados (monotônicos no shutdown):** `Idle` → `Running` → `StoppingProducers` (Fase 1) → `StoppingFrontBack` (Fase 2) → `StoppingRenderFences` (Fase 3) → `DrainingWorker` (Fase 4) → `Stopped` (`Reset()` volta `Stopped → Idle` só no início da sessão seguinte).
- **Invariantes e não-silêncio (`AGENTS.md` 5.1):**
  - `Shutdown()` é **idempotente** (seguro chamar duas vezes, de `Idle`, ou após `Load()` parcial em `src/core/core.cpp:399, 433`), sempre na thread de controle da sessão (`EmuControlThread`), nunca numa thread gerenciada.
  - Registrar gancho fora de `Idle`/`Running`, desarmar fora de ordem ou chamar `Reset()` fora de `Idle`/`Stopped` loga `LOG_ERROR` `[SessionLifecycle]` e incrementa contador de violação (nunca engole calado).
- **As quatro fases em `System::Impl::ShutdownMainProcess()` (`src/core/core.cpp:485-542`):**

| Fase | Estado | O que executa em ordem | O que drena / garante (pós-condição) |
| --- | --- | --- | --- |
| **1** | `StoppingProducers` | (1) `debug_service.reset()`, `SetShuttingDown(true)`, `is_powered_on=false`, `stop_event.request_stop()`, `ADPF::Shutdown()`; captura `(program_id, title)` antes de liberar `app_loader` para o `frame_stats.End()`. (2) **`gpu_core->BeginShutdown()`** (novo): marca `shutting_down=true`, acorda `sync_cv` (`WaitForComposite`), chama `sync_ops.Stop()` + `ServeSyncRequests()` (destrava qualquer `CPUCore` em `WaitForSyncOperation`/`OnCPURead` **sem** parar `GPU`/`GPUBack`/`VulkanWorker` ainda, para que `WaitForHostRead` em voo conclua normalmente), `CmdDiag::Cancel(true)` e acorda `FrontWake::SessionEvent()`. (3) `core_timing.SyncPause(false)`, `Network::CancelPendingSocketOperations()`, `kernel.SuspendEmulation(true)`, `kernel.CloseServices()`, `kernel.ShutdownCores()`, `services.reset()`, `service_manager.reset()`, `fs_controller.Reset()`, `cheat_engine.reset()`, `core_timing.ClearPendingEvents()`, `audio_core.reset()`. | **Zero produtores vivos** (`CPUCore_0..5`, serviços HLE, `debug_service`, áudio) tocando `GPU`, `Memory`, caches ou `SyncRequests`. Sem deadlock em `SuspendEmulation` (nem `WaitForSyncOperation`, nem `WaitForComposite`, nem `WaitForHostRead`). |
| **2** | `StoppingFrontBack` | (1) **`gpu_core->StopFrontAndBack(program_id, title, title_known)`**: acorda `FrontWake::SessionEvent()`, junta `ThreadManager::thread` (`GPU`); o fim do laço em `gpu_thread.cpp:185` passa **`split.Stop(/*session_end=*/true)`** (junta `GPUBack` sem rodar `on_stop`/`TakeDrawThread`). (2) `CmdDiag::AfterJoin()`, dreno residual de `sync_ops` + `ServeSyncRequests()`, `frame_stats.End(program_id, title, title_known)`. (3) **`SessionLifecycle::Current().Hooks().Clear()`** (desarma os 4 ganchos + `RenderPages::session`). | `GPU` e `GPUBack` juntados; **zero chamadores** dos 4 ganchos (prova por ordem de fases); zero produtores de pacotes para `GPURender`. |
| **3** | `StoppingRenderFences` | **`gpu_core->StopRenderAndFences()`** → `VideoCore::RendererBase::StopThreads()` (no-op padrão; em `RendererVulkan` → `RasterizerVulkan::StopThreads()`): (1) se `render_thread`: `render_thread->Stop()` (drena pacotes pendentes e junta `GPURender`), `scheduler.SetOwnerCheck(nullptr, nullptr)`, `fatal_halt=false`; (2) **`fence_manager.Stop()`** (novo método explícito chamando `StopFenceThread`, juntando `GPUFencingThread` **antes** da Fase 4); (3) drena/aguarda workers de compilação de `pipeline_cache` (`workers`, `translation_workers`, `serialization_thread`) para cessar notificações em `shader_notify`; (4) retira `command_capture` se ativo. | `GPURender`, `GPUFencingThread` e workers de pipeline parados; apenas a thread de controle acessa `Scheduler`, caches e `StateTracker`. |
| **4** | `DrainingWorker` → `Stopped` | (1) **`gpu_core->DrainWorker()`** → `RendererBase::DrainWorker()` (em `RendererVulkan`: `scheduler.WaitWorker(); scheduler.Finish();`, com `channels`, `Maxwell3D`, `shader_notify`, `state_tracker` e todos os caches **ainda vivos**). (2) `app_loader.reset()`, `gpu_core.reset()` (membros de `GPU::Impl` ordenados para `renderer` destruir antes de `channels` e `shader_notify`, removendo o hack `get_deleter()`/`release()` de `gpu.cpp:124-127`; `~RasterizerVulkan` verifica idempotentemente que Fases 2–4 rodaram e faz fallback com `LOG_WARNING` se não), `host1x_core.reset()`, `perf_stats.reset()`, `cpu_manager.Shutdown()`, `debugger.reset()`, `general_channel_event`/`context.reset()`, `kernel.Shutdown()`, `ListDiag::EndSession()`, `ReportHealth()`, `stop_event={}`, `Network::RestartSocketOperations()`, `arp_manager.ResetAll()`. | `VulkanWorker` drenado antes de qualquer destrutor de cache ou canal (elimina pela raiz `32.209`); estado `Stopped`; 2ª partida no mesmo processo (`Stats-B1`) começa limpa. |

- **O que os quatro ganchos globais viram (`VideoCommon::SessionHooks` dentro de `SessionLifecycle`):**
  - Substituem os 4 `inline` soltos (`RenderThread::draw_thread_hook`, `RenderPages::stream_write_hook`, `RenderThread::front_drain_hook`, `RenderThread::flush_carried_hook`) e `RenderPages::session` por um único bloco de estado possuído por `SessionLifecycle` (`SessionLifecycle::Current().Hooks()`).
  - As funções inline de leitura no caminho quente (`TakeDrawThread`, `NoteStreamWrite`, `WaitRenderAtFrontDrain`, `FlushCarriedOnBack`, `RenderPages::SessionMarks`) mantêm custo idêntico (uma carga atômica acquire, sem mutex nem alocação).
  - Armados via `RegisterRenderHooks(owner, ...)` na criação do `RasterizerVulkan`; desarmados na **Fase 2** (`Hooks().Clear()`), com `ClearIfOwner(this)` idempotente no `~RasterizerVulkan` só para falha de construtor (logando aviso `[SessionLifecycle]`).

#### 10.5.3 Parte B — Poda das políticas decididas (de 45 para 23 políticas em `src/core/policy_registry.h`)
Regra (`10.2`): sai todo modo que não é padrão vigente, nem exato de padrão relaxado/mitigação, nem `verify` dele, nem tem A/B aberto em `windows-pending.md` ou `10.3`. Chave removida passada em `EDEN_POLICY` vira erro explícito ("unknown policy", `AGENTS.md` 5.1).

1. **22 políticas removidas inteiras (fixadas no padrão promovido ao `main`):**
   - **Exatas já no `main` / bissecção encerrada (16):** `held_write_merge` (`on`), `buffer_table_depth_on_color` (`null`), `alias_copy_upload` (`skip`), `front_instance_loop` (`on`), `buffer_table_depth_compare` (`bind`), `compute_write_order` (`barrier`), `draw_shortcuts` (`on`), `quiet_invalidations` (`on`), `ring_shortcuts` (`on`), `macro_on_back` (`on`), `front_publish` (`back-idle`), `geometry_bind_memo` (`on`), `front_wake` (`event`), `front_release_notes` (`all`), `qmd_read` (`inline`), `inline_upload_runs` (`run`).
   - **Substituídas / encerradas / rejeitadas (6):**
     - `held_write_answer` (fixo `mirror`; E5 criará sua própria política limpa para o novo mapa de páginas);
     - `guest_memory_import` (sonda UM-0 encerrada, `off`; apaga sonda);
     - `draw_sides` (fixo `split` onde `UsesSplitBody()`; apaga `draw_sides=parallel`, `src/video_core/draw_side_worker.h`, a thread morta `DrawSideWorker`, `src/tests/video_core/draw_side_worker.cpp` e o macro `DRAW_SIDE_BACK_ONLY` dos caminhos quentes; move `Relax()` para um helper mínimo sem thread);
     - `buffer_commands` (remove a política e o modo `verify`; `BufferCommands::Stager` segue interno sob `render_thread=on` até E2);
     - `uniform_stream_reuse` (apaga política, `src/video_core/buffer_cache/uniform_stream_reuse.h` e testes; já marcada em `plan.md` 4);
     - `release_landing` (fixo `at-once`; remove `fenced`/SL-2 e os perfis `sl`, `sl-todas`, `combo-sl`).
2. **6 políticas enxugadas (modos intermediários/rejeitados removidos):**
   - `native_table_pointers`: sai `direct` → fica `bind` (padrão), `off`.
   - `vk_pipeline_cache`: sai `driver` → fica `auto` (padrão), `app` (`capture_compat`).
   - `guest_counter_read`: sai `inline` (JIT-CLOCK parado) → fica `plain` (padrão), `fenced` (exato).
   - `gpu_list_reads`: sai `cut` forçado → fica `auto` (padrão), `entry` (exato), `verify` (`32.115`).
   - `render_thread`: saem `lent` e `verify` (degraus PD-2 E2/E3) → fica `on` (padrão relaxado), `off` (exato/`capture_compat`).
   - `native_read_back`: saem `trap` e `trap-async` → fica `trap-early` (padrão relaxado), `fence` (exato), `trap-early-check` (`verify`).
3. **17 políticas mantidas intactas** (mitigações com exato, `verify` ou A/B aberto em `windows-pending.md`/E0):
   `held_write_grain` (`grain-4`/`legacy-64`, alias `EDEN_DIRTY_GRAIN`), `contained_images` (`discard`/`keep`), `native_gpu_time` (`nanoseconds`/`legacy-ticks`), `barrier_noop_fallback` (`on`/`off`), `texture_handle_float_arm` (`accept`/`refuse`), `native_form_bits` (`warn`/`refuse`), `native_acquire_fences` (`idle`/`force`/`quiet`), `gpu_written_lists` (`indirect`/`cut`/`off`), `macro_memory_reads` (`snapshot`/`drain`/`verify`), `diag_skip` (`off`/`draw-calls`/`draws`/`draws-dispatches`), `superseded_targets` (`sweep`/`keep`), `acquire_answer` (`noted`/`drain`/`verify`), `gpu_thread_placement` (`pin`/`off`), `capture_compat` (`off`/`on`), `macro_query_reads` (`stale`/`exact`), `collector_reach` (`skip-free`/`legacy`), `acquire_equal` (`latched`/`drain`).
   *(Total: 22 removidas + 6 enxugadas + 17 intactas = 45; registro cai para **23 políticas**.)*
4. **Perfis e docs no mesmo commit da poda:** `tools/windows/vibeden.profiles.psd1` remove perfis mortos (`sl`, `sl-todas`, `combo-sl`, `nrt`, `nrta`, `iur`, `qmdi`, `sl134`), atualiza `base-nova` e `antigo` para citar só as 7 políticas sobreviventes da base nova (`gpu_thread_placement`, `render_thread`, `macro_query_reads`, `gpu_written_lists`, `acquire_equal`, `native_acquire_fences`, `native_read_back`), e atualiza `docs/env-switches.md`, `docs/code-index.md` e `docs/plan.md` 4.

#### 10.5.4 O que NÃO muda, verificação e critério de aceite
- **Não muda:** semântica de renderização, coerência de cache, escalonamento de macros, `SyncRequests` (reaproveitado na Fase 1/2), `StopFenceThread` (reaproveitado na Fase 3), `TimingThreadStop` (`core_timing.cpp`), `src/yuzu/` (outra sessão).
- **Testes novos (Parte A, `src/tests/video_core/session_lifecycle.cpp` no `frame-stats-harness`, `-O2`, TSan e ASan+UBSan):** (1) ordem estrita das 4 fases; (2) idempotência (`Shutdown` repetido, de `Idle`, e de falha parcial de `Load`); (3) desarme dos 4 ganchos + `session` entre Fase 2 e Fase 3, mais `ClearIfOwner` em fallback com aviso contado; (4) erro contado em registro/reset fora de estado; (5) teste concorrente TSan com produtor chamando `NoteStreamWrite`/`FlushCarried` encerrado antes do `Hooks().Clear()` na Fase 2; (6) mutantes dedicados em `tools/frame-stats-harness/session-lifecycle-mutants.py` (100% derrubados).
- **Harnesses e checks (`AGENTS.md` 6):** `frame-stats-harness`, `policy-harness` (contagem para 23 políticas + mutantes das políticas mantidas), `back-stats-harness`, `command-list-harness`, `gpu-written-lists-harness`, `sh tools/msvc-check/run.sh <base>` com 0 achados.
- **Windows:** partidas de abrir e fechar (`quit` e menu) nos 4 jogos + 2ª partida no mesmo processo (`Stats-B1`) sem travamento nem crash `0xC0000005` (`[Health]` presente, 0 erros `[SessionLifecycle]`); quadro do Ocarina e do FE igual dentro do ruído (orçamento `AGENTS.md` 4).
- **O que derruba:** travamento ou crash ao fechar/abrir que a ordem de 4 fases não explique, regressão > 3% em qualquer jogo de referência, ou quebra de `capture_compat=on` / `antigo` / Switch 1.


<!-- moved from docs/critical-path-study.md -->

### 10.114 Leitura parcial do teto `EDEN_VOLATILE_PAGES=1` (2026-11-29, recortes do usuário)

Um braço ligado, reconhecido pela linha `[VolatilePages]` do experimento `42dd5b7d`. Faltam `.info` e CSV de quadro,
então build exata, jogo/cena, mod e comparação com `off` seguem por confirmar. As duas séries usam janelas de cerca de
4 s com defasagem de ~2 s no fim da janela. Tratar os totais por série.

| Linha | Janelas | Medido |
| --- | ---: | --- |
| `Write page census`, 37,9–78,0 s | 11 | 8.668–14.205 incidências/s, mediana 10.804. O censo atingiu 3.072 páginas em duas janelas (3.413 e 41 incidências fora da tabela). |
| `[VolatilePages]`, 36,0–76,0 s | 11 | 346–949 páginas ativas. 1.669–3.202 admissões e 1.664–3.241 expirações por janela. As duas janelas com recusa somam 11.337 passagens; as outras nove somam zero. |
| `slow writes/s`, soma por núcleo, 37,9–78,0 s | 11 | 286.537–988.088/s. Nas três janelas finais, 304.839–307.670/s. |
| `back-to-clean transitions skipped` | 11 | 3,96–6,49 milhões por janela, cerca de 0,99–1,62 milhão de incidências de página/s. |

- **Leitura do mecanismo (verificado):** `VolatilePages::KeepMask` soma uma incidência por página mantida suja em cada
  passagem de `WordManager::ForEachModifiedRange`. A mesma página pode contar muitas vezes. No caminho Vulkan,
  `SynchronizeBuffer` recorta faixas modificadas pela GPU antes de `UploadMemory`. A linha quantifica a frequência
  da decisão de manter sujo; bytes efetivos de staging/upload exigem os contadores desse caminho.
- **Leitura preliminar:** se for a mesma cena do FE do 10.111, ~10,8 mil/s contra a referência histórica de ~40 mil/s
  equivale a ~73% de redução nas incidências do censo. A referência histórica de `slow writes/s` do FE em `mirror` era
  1,1 M/s (10.110), frente a ~305 mil/s no fim deste recorte. Ambas as comparações são entre rodadas. O censo mede
  passagens por página, e o tempo de espera precisa da linha `Cache locks` ou de ETL.
- **Decisão pendente:** o braço confirma admissão e retenção com os limiares do experimento (4 passagens em 500 ms,
  expiração de 1 s). A expiração basta para produzir readmissões na mesma cena. Para decidir sobre 10.113 [B3], ainda
  faltam os braços `off/on` casados, quadro e `1% low`, `Cache locks`, ocupação da Trás, bytes enviados e imagem. O
  recorte não mede os pares distintos (página, época) de [B2].

### 10.122 Ordem em quatro passos da desserialização (de `c0f3be67`, 2026-11-30; substituída por 10.123 no mesmo dia)

**Ordem.** Nada de contrato antes de o teto aparecer na base de hoje (`AGENTS.md` 4.2).

1. **Etapa 0, medidas sem código** (build do `dev` de hoje, `Release`, `medio`; FE na praça com o mod `60 FPS`, pares
   alternados contra o padrão, **uma chave por braço**; no Ocarina, embaixo da sacada, só M2 a M4 e M6):
   - **M1** `EDEN_POLICY=gpu_written_lists=off`, só no FE (lá não há página de lista; imagem igual em 9.4): teto de
     todo o corte de lista (5.1 e 5.5 juntos).
   - **M2** `EDEN_IDLE_SUBMIT_US=50` e `=300`. **M3** `EDEN_CONSUMED_EARLY=1`; `e2_samples_budget=e2-2`.
     **M4** `EDEN_FLUSH_DRAWS=256` e `=384`. **M5** `EDEN_SPECULATIVE_HANDLES=1` (o braço C de 10.108): teto de 4.3.
   - **M6** `render_thread=off` contra `on` (pedido de 10.109, ainda aberto): diz se a render se paga.
   - **M7** ETL de trocas de contexto com admin (usuário), FE com o mod e Ocarina, padrão: quem espera quem hoje.
   - De cada partida: quadro e cauda pelo CSV, `Threads:`, `Back thread`, `Render thread` (alcances por sítio),
     `Split drains by caller`, `Cache locks`.
2. **Etapa 1, experimentos baratos** (`AGENTS.md` 4.1: `getenv`, desligado, uma linha de log, `msvc-check` e os
   harnesses que já cobrem; um build, medidos em grupo e separados só com regressão):
   - **X1** giro e publicação da trás por número (giro 8.192, `PublishEvery`, piso pós-dreno, `AfterIdle`). Move:
     `back idle episodes/s` e o giro da trás. Previsto 0 a 1 ms (hipótese: giro não é trabalho do caminho crítico).
   - **X2** `RecordEarlyDownloads` pousa os prontos antes do orçamento; `read_early_dropped` separado por causa.
     Move: descartes/s e `Read back wait`. Previsto 0 a 0,5 ms.
   - **X3** corte sem a render (`front_waiting`, sem `WaitForRenderAtDrain`, com `ThrowIfFatalHalt`) e o contador do
     tempo que essa espera custa hoje. Só entra se M1 der ≥ 1 ms no FE, ou pelo Ocarina (149 ms/s de corte, 10.1).
     Relaxado declarado: report que a render grava e o jogo usa como palavra de lista seria lido velho (sem caso).
     Antes do pedido, conferir o `NoteSync` da referência. Imagem: Ocarina e Bananza.
   - **X4** `FrontTakeListDraw` só cai com `owner.Any()`. Ocarina; imagem. **X5** anel de 128, por build, só se o
     `draw slot` passar de 1 ms por quadro nos logs de M3.
3. **Ponto de parada.** Com as Etapas 0 e 1 lidas, o que ficou tem de somar ≥ 2 ms ou melhorar a cauda no FE com o
   mod. Se não somar, replaneja-se antes de qualquer desenho.
4. **Etapa 2, desenhos de contrato** (um desenho e um delta cada; só o que tiver teto ≥ 1 ms na Etapa 0):
   - **C1** `OnCPUWrite` fora da trava (4.1; é a fundação E5). Entra se M7 puser a espera núcleo↔trás no caminho.
   - **C2** tabela de handles sem `Finish` sob trava (4.3, D4). Entra se M5 der ≥ 1 ms; decide entre promover o
     especulativo (relaxado) e o exato.
   - **C3** alcances da trás pela render, sítio a sítio (6.2, D9, D1), pelos maiores de `E waited for R`.
   - **C4** QMD na frente (5.2, D10). Entra se os drenos por acquire de QMD passarem de ~30 ms/s.

**O que o desenho tem de trazer (é o que a revisão confere; falta de um item é [B]):**
1. Base no commit de hoje, por arquivo e símbolo; a RFC cita linhas de três builds antigas.
2. Grandeza direta, faixa prevista e o que derruba, com o teto da Etapa 0 citado.
3. **Tabela de estado:** cada campo que o caminho de hoje lê ou escreve sob a trava ou a espera que sai, quem mais o
   toca, em que thread, e o que o protege depois.
4. **A intercalação ruim escrita passo a passo**, com a ordem de memória de cada lado, e por que não acontece.
5. O que a referência faz (`xFritchx` `main`, `xLichx` `nx2`: arquivo e símbolo) e por que se segue ou não.
6. Política: desligado é o caminho antigo intacto; modo no log; contador de quando age; exato selecionável.
7. Teste que falha sem a mudança; onde há par de barreiras, litmus de duas threads com bytes reais.
8. O que difere do que já caiu: `EXP35`, páginas voláteis, E2-1, E2-3, `OP_DISPATCH`, `occl-lean`.

Por desenho, além disso:
- **C1:** o que substitui cada efeito de `BufferCache::OnCPUWrite` além de marcar a página; a janela de escrita
  perdida; a objeção de 10.65.1 (contagem de cache ≥ 1, `VirtualProtect` e TLB a ~55 mil páginas/s); de onde sai
  `GPU_MOD`; quem escreve o mapa de presença de texturas (a render registra imagens); o custo do lado da trás
  (10.113 B2); por que este e não as páginas voláteis. `PAGE_HELD_R_UBO` sai junto com 6.3.
- **C2:** a escrita do jogo entre a coleta e o pouso; a profundidade da trava recursiva; o que muda nos dois caches
  com as travas soltas no meio do `PrepareDraw`. Avaliar primeiro a forma sem soltar trava: a trás baixa a tabela
  pelo caminho de leitura que já existe (`DownloadMemoryForRead`) antes de pegar qualquer trava do draw, e o draw
  segue postado (hipótese do planejador).
- **C3:** por sítio, o registro exato que diz que a render tem trabalho pendente naquela faixa (o molde de
  `EXACT_QUERY_FLUSH`), antes de pacote novo; em fence, a lista dos efeitos visíveis ao jogo e a ordem deles.
- **C4:** a janela parcial de 256 B, `upload_pending` e `FlushPartial`, o conjunto de invalidação, e a contagem de
  cópias inteiras contra incrementais que explique os 10% do perfil.

**Derrubaria o plano:** M6 com `render_thread=off` igual ou melhor (o rumo vira cortar alcances ou a própria
render, não C3); M1 de novo em 0,0 ms (o corte sai da fila no FE); M7 sem espera núcleo↔trás no caminho (C1 cai).

<!-- moved from docs/critical-path-study.md -->

### 10.250 Re-revisão de P2-B (10.249, sobre `2f403f42`) (revisor, 2026-12-05)

**[B] P2-B, a prova ainda nasce antes de o cache confirmar o alvo.**
A proposta preserva a cópia em software quando recusa a prova. O
problema remanescente é que um draw aceito pode entrar na fila e
deixar marcas de render mesmo se a configuração falhar. O fim de
`TryPostDraw` ainda envia o pacote com `slot.configured=false`.
Mesmo quando a primeira metade configura, uma leitura de tabela
staged recusada no render pode converter o pacote no caminho de
draw falho, antes da atualização de alvos. O clear sem canais ou
aspectos habilitados também pode ser aceito por `TryPostClear` e
retornar antes de chegar ao cache. O predicado `writes` desse clear
protege as marcas desse pacote, mas marcas preexistentes são
suficientes para passar pelo filtro de 10.249. Em ambos os casos a
aceitação em E não estabelece `GpuModified` no objeto real
(`vk_rasterizer.cpp:3392–3459,3899–3934,4084–4133,4620–4647`,
`vk_graphics_pipeline.cpp:2855–2875`,
`texture_cache.h:855–892,2784–2800`).

O caso de fechamento usa uma superfície limpa com marcas
preexistentes, um produtor aceito que falha antes de atualizar os
alvos e um blit 1:1 seguinte. Se a tabela for preenchida na aceitação,
a geração pode permanecer igual porque nenhum objeto chegou a ser
marcado como escrito. O blit passa na prova e `must_accelerate`
suprime a escolha que faria a cópia em software. Volta então a
diferença observável no DMA de 10.248. O contador de falha no
playback não detecta a falsa prova porque o caminho forçado pode
responder sucesso. Um mutante que registra na aceitação no lugar
da confirmação precisa falhar nesse teste.

**Como eu fecharia.** Publicar evidência a partir do cache que
confirmou `GpuModified` na imagem efetivamente resolvida. Começar
pelos comandos síncronos que já podem devolver essa confirmação
no retorno. Se forem necessários draws postados para atingir o
gargalo, usar confirmação do render com identidade do objeto e
posição no fluxo. E lê o que já está confirmado sem esperar e
mantém a decisão atual quando a imagem exata ou a validade da
confirmação estiver incerta. Separar no teste o produtor confirmado,
o no-op e a falha antes de marcar o alvo. Conservar o blit → DMA com
a cópia de software e sem um flush inserido pelo teste. Uma época
de revogação protege evidência válida. Ela não substitui a
confirmação inicial nem demonstra que o lookup do blit escolheu a
mesma imagem.

**[D] Custo e cobertura.** Medir primeiro a fração e o tempo dos
blits já acelerados que a prova conservadora alcança no FE. Medir
também custo de manter a tabela por draw e perda de cobertura por
revogação global. Se a cobertura e a espera não se moverem, auditar
a origem das esperas de `blit or copy` antes de ampliar o registro.
Separar no `proven-verify` discrepância da prova e revogação durante
o catch-up. Um acerto confirmado antes da espera pode perder
validade à chegada do comparador.

**Verificação.** Conferência do delta e sonda de fonte das saídas de
draw, clear e blit. P2-B em desenho. Sem build integrado ou jogo
Windows nesta revisão.

<!-- moved from docs/critical-path-study.md -->

### 10.256 Parecer do delta de desenho P2-B (10.251) sobre `b06e0dc` (revisor, 2026-12-05)

**Veredito:** bloqueado. [B] abertos: P2-B-B1 (tardio). A publicação após `GpuModified` fecha
os produtores aceitos que falham/no-op de 10.250; resta a exceção de formato no lookup linear.

- **[B] P2-B-B1 (tardio) — `count == 1` não garante que `FindImage` aceite essa imagem (verificado).**
  A exceção depth de 10.251 item 2 aceita formato diferente com mesmo `BytesPerBlock`.
  `FindImage` usa esse relaxamento somente no ramo `IsSubresource`; no ramo `Linear`,
  `texture_cache.h:2039–2047`, continua exigindo `IsViewCompatible`, mesmo com
  `RelaxedOptions::Format`. Um alvo Zeta pitch-linear `D32_FLOAT` é suportado
  (`image_info.cpp:185–207`). Ele pode ser a única imagem registrada, já `GpuModified`,
  com endereço, tamanho, pitch e geometria iguais aos da superfície Fermi `R32_FLOAT`
  (ambos 4 B/texel). A prova proposta aceita; o lookup real recusa depth/color.
  Com o outro lado limpo/sem imagem, `GetBlitImages` retorna vazio em
  `texture_cache.h:2785–2790`. O blit original chama software; `must_accelerate=true`
  passa desse retorno, responde sucesso e suprime a escrita em RAM. Um DMA linear
  seguinte para buffer registrado pode então consumir o destino antigo, como em 10.248.
  Não depende de corrida nem de configuração inválida; não foi observado nos jogos desta árvore.
  **Fecha quando:** a prova for no máximo tão permissiva quanto o ramo real de `FindImage`
  para `Linear` (por exemplo, limitar a exceção depth ao ramo block-linear ou conferir a
  compatibilidade real no linear) e o teste conservar `blit → DMA linear`, sem flush artificial,
  nesse par de formatos. Incluir controle com formato linear idêntico e controle depth block-linear.
- **[D] P2-B-D1 — escritor e ordem da exclusão em E (hipótese de implementação).**
  10.251 item 1 declara escritor único sob `texture_cache.mutex`, mas manda E invalidar a
  mesma entrada sem essa trava. Um seqlock não serializa dois escritores; uma confirmação
  antiga ainda em voo também pode republicar a entrada após a exclusão pontual de E.
  Alternativa: manter a publicação compartilhada exclusivamente no cache e a exclusão por
  alvos pendentes numa estrutura pertencente a E, conferida em `(replayed..posted]` na consulta,
  usando `confirmed_packet` para não aceitar confirmação anterior ao alvo incompatível.
  Leitura sem snapshot estável deve recusar o post sem esperar. A escolha cabe ao fechamento;
  vira [B] se o diff permitir prova falsa que suprima o software ou introduzir espera/trava no hot path.
- **[D] P2-B-D2 — cobertura antes de ampliar (hipótese, mantém 10.250).** A tabela de 64 entradas,
  o censo `IsSoleRegisteredImage` e as revogações seletivas podem custar mais do que capturam.
  Medir fração/tempo dos blits já acelerados que chegam à prova, custo de manutenção no cache,
  espera deslocada ao render/leitor, quadro e cauda. Se a espera não se mover, parar a ampliação
  e auditar a origem de `blit or copy`; não há nova medida que justifique outra expansão agora.
- **Fora do diff:** nada; revisão de desenho, sem implementação P2-B nesta árvore.

**Rodou:** sonda nova GCC/C++20 `-O2 -Wall -Wextra -Werror`, 1 caso / 5 asserções:
condição linear extraída de `FindImage` e tabelas/enum reais de `compatible_formats.cpp`/`surface.h`;
geometria/endereço fixados iguais (não é cache integrado). Confirmou recusa `D32_FLOAT → R32_FLOAT`
com/sem broken views e aceite dos formatos idênticos. Arquivos da sonda em
`/tmp/vibeden-review-p2b/`; não entram no commit. **Não rodou:** harnesses já relatados,
mutantes/`msvc-check` (dispensa registrada), build integrado, GPU, blit/DMA real e jogo Windows
(nuvem não roda os jogos). A diferença de seleção do lookup é verificada; o efeito visual precisa
ser validado na implementação/Windows.
