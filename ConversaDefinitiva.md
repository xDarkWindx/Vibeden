# Conversa Definitiva — Do platô de 22–23 FPS aos 50–55 FPS no Ocarina of Time (64-bit)

Documento de trabalho conjunto entre sessões (criado em 2026-11-19 sobre `dev` `5401baf4` / build Windows `382d5611a8`, log `20261119-220236_Main_custom_382d561.txt`, perfil `db6007dc4f-Ocarina.json` e referência `xDarkWindx/xFritchx` `dbd3d091`, Fritchii v6.2). Objetivo: enxergar o **caminho completo** de ponta a ponta e debater antes de decidir a próxima rodada de implementação, parando de correr atrás de 1 gargalo pequeno por build.

---

## 1. Situação medida hoje (fatos, sem rodeio)

### 1.1 Prints Windows (`382d5611a8`, Ocarina na sacada, `stats: off`, MSVC 19.51)

| Braço | Frametime avg (min–max) | FPS avg | `1% low` | `> 40 ms/min` |
| --- | --- | --- | --- | --- |
| **Vibeden Base** (`policies: default`, `stats: off`) | **43,7 ms** (`40,3–50,0`) | **23 FPS** | `17,7 FPS` | `1265,3/min` |
| **Vibeden Combo** (`render_thread=on, pin, inline`, `stats: off`) | **45,1 ms** (`41,7–50,0`) | **22 FPS** | `18,6 FPS` | `1336,2/min` |
| **Fritchii v6.2** (`Clang 22.1.8`, mesma cena, mesmo hardware) | **18,7 ms** | **55 FPS** | `51 FPS` | `~0` |

### 1.2 Repartição por thread: Fritchii v6.2 vs Vibeden

| Thread | Fritchii v6.2 (`18,7 ms` / **55 FPS**) | Vibeden (`db6007d` / `382d561`, **22–23 FPS**) | Leitura |
| --- | --- | --- | --- |
| **Front (`GPU`)** | **16,2 ms** (em paralelo) | ~20 ms, mas passa **469 ms/s** parado em `drains` (`~2.384/s`) | Serializado com `Back` |
| **Back (`E`)** | **16,7 ms** (`Limited by back`) | **~39 ms/quadro** | **+22,3 ms (2,3× mais lento)** |
| **Render (`R`)** | **16,6 ms** (em paralelo) | **~16 ms** (`R busy 35%` em `45 ms`) | **Empatado com o Fritchii!** |
| **Game / GPU** | `12,8 ms` Game · `8,6 ms` GPU (`47% busy`) | GPU ociosa esperando CPU | 100% CPU-bound |
| **Quadro total** | `max(16.2, 16.7, 16.6)` = **18,7 ms** | **43,7 ms** (base) / **45,1 ms** (combo) | **2,4× mais lento** |

**Conclusão central:** nosso `Render` (`R`) já custa **~16 ms** — empatado com o Fritchii v6.2 (`16,6 ms`). Todo o abismo entre **22–23 FPS** e **55 FPS** está em:
1. Nossas 3 threads (`Front ⇄ Back ⇄ Render`) **não correm em paralelo** (drenos do `Front` e catch-ups de `E` em `R`).
2. Nosso `Back` (`E`) gasta **~39 ms/quadro** contra **16,7 ms** no Fritchii v6.2.

---

## 2. O que o log `382d561` (`EDEN_BACK_THREAD_STATS=1`) acabou de provar

Comparação direta do combo em `db6007d` vs `382d561` (já com `T1 + A1 + A2 + S1 + H1`):

- **`PD2-E5-T1` (`FlushDeferredClear` 3ª thread):** `owner checks (must be 0, process): on E 0, on R 0, third thread 0, draws off R 0` — **resolvido 100%**.
- **`PD2-E5-A1` + `PD2-E5-A2` (ACR por modo + fast-path não-condicional):** **cortou 100% dos ACRs do Zelda!**
  - `conditional rendering asked: override 0/s, true 37.750/s, false 8.410/s, conditional 0/s, compare values 0/s, fast end posted 0/s, fast skipped 46.161/s`.
  - `E caught R up by entry: query` **despencou de 26.006/s → 1.135/s** (**−96%**).
- **Por que o FPS não subiu mesmo cortando 25.000 catch-ups/s?!**
  - **Porque `memory flush` explodiu de `2.895/s` → `22.211/s` no mesmo instante!**
  - Linha real do log `382d561` (janelas 62–78 s):
    - `E caught R up 26397/s` (`wait for idle 153/s, query 1135/s, blit or copy 59/s, memory flush 22211/s, lend draw 232/s, other 1287/s`)
    - `draws posted 52788/s`, `clears posted 1203/s`, `counter reports posted 48520/s`, `counter resets posted 47824/s`, `run on E for samples room 1024/s`
    - `lent by reason: mesh 1258/s, handle tables 7/s`
    - `ring high-water 64 of 64, full 0/s`
    - `R busy 35.0%, idle 65.0%`
    - `Acquire answer (acquire_answer=noted)`: `fresh 2373/s` (`not met (then drained) 1005/s`, `drained because not gequal 490/s`) + `polls 889/s` (`drained because not gequal 889/s`) → **~2.384 drains/s do Front**.
- **Causa verificada do `memory flush 22.211/s`:** em `src/video_core/renderer_vulkan/vk_rasterizer.cpp:2568` (`FlushRegion`) e `:2655` (`MustFlushRegion`), chamamos `CatchUpRender(CatchUpSite::MemoryFlush)` **incondicionalmente**, antes de testar se a faixa foi escrita pela GPU. Antes do `A2`, `AccelerateConditionalRendering` já tinha estacionado `R` microsegundos antes, mascarando esses 22.211/s de flushes limpos; quando `A2` tirou o catch-up do ACR, a espera migrou inteira para `FlushRegion` / `MustFlushRegion`.

---

## 3. Onde vão os ~39 ms do nosso `GPUBack` (`db6007dc4f-Ocarina.json`, medido)

Árvore real de `BackLoopImpl<0>` (`11,90%` da CPU total = `100%` de `E`):

| Bloco dentro de `GPUBack` (`E`) | % de `E` | ~ms/quadro | O que é |
| --- | ---: | ---: | --- |
| `TryPostDraw` (`ConfigureSplitImpl` + `BindHostStageBuffers` + `CaptureHandles`) | **33,9%** | ~13,2 ms | `BindHostStageBuffers` ~14,1%, `CaptureHandles` 4,7%, resto `ConfigureSplitImpl` |
| `BackLoopImpl` self (spin 8192 esperando `Front`) | **11,1%** | ~4,3 ms | `Front` preso em drains (`2.384/s`) |
| `KeplerCompute::CallMethod` (`NativeQmdScheduler` 5,4% + `AccelerateInlineToMemory` 5,1%) | **10,7%** | ~4,2 ms | Dispatches + inline uploads em `E` |
| `ResetCounter` (5,2%) + `ProcessQueryGet / TryPostQuery` (5,0%) | **10,2%** | ~4,0 ms | Queries / resets + `Fill` de delta |
| `AccelerateConditionalRendering` (`CatchUpRender → Park`) | **9,6%** | ~3,7 ms | Em `382d561` cortado em `A2`, mas **migrou para `memory flush 22.211/s`** |
| Outros (`Maxwell3D` fora `ProcessMethodCall`, `FragmentBarrier`, `MemoryFlush`, etc.) | **24,5%** | ~9,6 ms | — |

---

## 4. O caminho completo (4 blocos verificados no `xDarkWindx/xFritchx` v6.2)

Todos os mecanismos abaixo foram conferidos diretamente no código do Fritchii v6.2 (`dbd3d091`):

### Bloco 1 — Destravar `E ‖ R` de vez (`E caught R up`: `26.397/s` → `< 1.500/s`)

1. **`FlushClean` em `FlushRegion` e `MustFlushRegion` (`22.211/s` = 84% de todos os catch-ups):**
   - Referência: `OneFollowerFlushClean(addr, size, which)` em `xFritchx` `vk_rasterizer.cpp:6709-6747` e `:6869-6875`.
   - Mecanismo: antes de `CatchUpRender(MemoryFlush)`, `E` testa se a faixa é limpa:
     - `BufferCache`: testa bitmap lock-free de páginas escritas pela GPU (já temos `SessionGpuWrittenPages()`).
     - `QueryCache`: filtro de páginas com query ativa/postada.
     - `TextureCache`: só exige `R` quando `which` inclui `TextureCache` (e com `R` alcançado + sem página no filtro de texturas).
   - Efeito: se limpa, `FlushRegion` retorna e `MustFlushRegion` retorna `false` sem `CatchUpRender`.
2. **Demais catch-ups visíveis no log `382d561`:**
   - `other 1.287/s` (`FragmentBarrier` / `TiledCacheBarrier`): postar `FragmentBarrier` como `PacketKind`.
   - `lent by reason: mesh 1.258/s`: no Fritchii v6.2, `PlayableKinds` já inclui `Mesh` (`vk_one_follower_draw.cpp:74`).
   - `AccelerateInlineToMemory` (`5,0%` de `E`) e `DispatchCompute` (`FRITCHII_ONEF_OP_INLINE`, `FRITCHII_ONEF_OP_DISPATCH`).
3. **Anel de pacotes (`high-water 64 of 64` em todas as janelas):**
   - Hoje nosso anel tem 64 slots fixos (~18 KB cada); o Fritchii v6.2 usa um anel contíguo de tamanho variável de **2 MiB** (`one_follower.cpp:71`). Testar/crescer o anel (ou passar para payload compacto/variável) para parar de saturar em rajada.

### Bloco 2 — Destravar `Front ‖ Back` (`~2.384 drains/s`, `469 ms/s` do `Front` parado)

No log `382d561`, `Acquire answer (acquire_answer=noted)` mostra:
1. **`1.379/s` drenados só por `not gequal`** (`490/s` fresh + `889/s` polls): hoje `acquire_answer=noted` recusa todo acquire `equal`. Referência: `EqualMetWithoutDrain` em `xFritchx` `puller.cpp:550`.
2. **`1.005/s` por `not met` + polls drenando todo turno:** referência usa válvula de poll em `CanResumeAcquire` (`puller.cpp:718`: só drena no 16º poll não atendido ou após 1 ms) e `OneF::SemOnE()` (`vk_rasterizer.cpp:6376`) para semáforos `Payload` simples resolvidos em `E` sem estacionar em `R`.
3. **Nota importante:** destravar o `Front` ajuda **tanto a base quanto `render_thread=on`** (na base, `Front` também gasta `459 ms/s` esperando `drains`).

### Bloco 3 — Cortar o trabalho interno do `Back` (`E`: `~39 ms` → `~17 ms`)

Mesmo com `E ‖ R` e `Front ‖ Back` em paralelo, `E` ainda gasta ~2× mais que o `Back` do Fritchii v6.2 (`16,7 ms`). O que o Fritchii v6.2 faz em `E` (`fritchii_fill_cuts.h`, `fritchii_delta_path.h`, `fritchii_occl_lean.h`):
1. **Memo de bindings em `E` (`UBO_KEEP`, `FILL_GEOM_KEEP`, `FILL_UPDATE_KEEP`, `KEY_KEEP`, `HANDLE_PROG_KEEP`):**
   - Evita refazer tradução, lookup de buffer e `Synchronize` de vertex/index/UBO a cada draw quando os registradores, mapeamentos e gerações de páginas sujas não mudaram (`BindHostStageBuffers` sozinho é **14,1% de `E`**).
2. **`OCCL_LEAN` (`fritchii_occl_lean.h`) + delta path sem texturas (`fritchii_delta_path.h`):**
   - Em draws de teste de oclusão (sem escrita de cor e sem `discard`/depth-write/store — o comentário do Fritchii cita ~2.570 de ~3.420 draws/quadro em Kakariko!), usa pipeline sibling sem fragment shader, pulando todo o estágio de pixel em `E` (UBO/storage/handles) e em `R` (texturas/descritores). **Atenção:** é geral por estado de hardware (zero `if` por jogo).

### Bloco 4 — Compilador (`Clang` + PGO)

- O print do Fritchii v6.2 (`55 FPS`) está compilado em **`Clang 22.1.8`**; o nosso (`22–23 FPS`) está em **`MSVC 19.51`** sem PGO.
- **Aviso importante sobre a comparação de 55 FPS:** conforme `docs/findings.md:129`, o Fritchii também liga por padrão patches específicos de título para o Ocarina ("Max Resolution" e "Dynamic FPS"). Nós **não** portamos remendos por título (`AGENTS.md` 4), mas a diferença de `16,7 ms` vs `39 ms` no `Back` e de paralelismo `Front ‖ Back ‖ Render` é **arquitetural e geral**.

---

## 5. Pontos em aberto para debater antes de decidir

1. **Ordem dos blocos (qual traz o maior ganho real de FPS primeiro?):**
   - **Opção A:** atacar o **Bloco 1 inteiro** primeiro (`FlushClean` dos `22.211/s` + `FragmentBarrier` + `Mesh` + anel) para finalmente destravar `E ‖ R` e ver o FPS real de `render_thread=on` sem o freio dos 26k catch-ups/s; depois **Bloco 2** (`Front` drains) e **Bloco 3** (`FillCuts` + `OCCL_LEAN`).
   - **Opção B:** atacar **Bloco 3** (`OCCL_LEAN` + memo de `BindHostStageBuffers`) ou **Bloco 2** (`Front` drains) antes/junto com `FlushClean`, porque melhoram **também a base** (não só `render_thread=on`).
2. **Sobre `OneFollowerFlushClean` (Bloco 1.1):**
   - Conferir se no nosso `vk_rasterizer.cpp` os `22.211/s` de `memory flush` vêm de `FlushRegion(..., BufferCache)`, de `MustFlushRegion(..., BufferCache)`, de `QueryHeldWriteMirror` (`vk_rasterizer.cpp:2954`!) ou de `TextureCache` — um contador por função ou leitura rápida dos chamadores de `E` garante que não sobra um 2º site de `MemoryFlush` escondido atrás do 1º.
   - Checar se `SessionGpuWrittenPages()` cobre 100% das escritas da GPU no `BufferCache` (inclusive sem `gpu_written_lists=cut` ou sob `render_thread=on` exato vs relaxado).
3. **Sobre o teto de FPS de cada bloco (sem superestimar!):**
   - Bloco 1 sozinho (`E ‖ R` livre): quanto libera na prática com `Back` ainda custando ~30 ms e `Front` drenando 2.384/s? (Estimativa realista: tira o combo de trás da base e deve passar para ~26–30 FPS, mas não chega a 50 FPS sozinho.)
   - Para chegar perto de **45–55 FPS**, precisamos da **soma** dos Blocos 1 + 2 + 3 (+ Clang/PGO no Bloco 4).
4. **Tamanho dos lotes antes de pedir build no Windows:**
   - Agrupar por **lote completo** (ex.: todo o Bloco 1 fechado e revisado antes de compilar no Windows), evitando pedir build para cortes isolados de 1–2 FPS.

---

## Revisor (sessão de revisão/análise), 2026-11-20: leitura da rodada `382d561`

Fonte: log `20261119-220236_Main_custom_382d561.txt` (combo `render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline`, com stats, janela 54–78 s) e dois prints sem stats (base 43,7 ms de média; combo 45,1 ms).

**O que os itens fizeram (medido no log):**
- **T1 funcionou:** o alarme de terceira thread foi a 0, no jogo e no shutdown.
- **O contador do A1 respondeu a pergunta:** os 50k/s de render condicional são todos dos modos `true` (41.143/s) e `false` (9.139/s); `conditional` e `compare values` deram 0/s. O jogo nunca usa o render condicional do host aqui.
- **O A2 fez o que devia:** 50.282/s pelo caminho rápido, e os catch-ups do tipo `query` caíram de 25.608/s para 1.232/s.
- **Mas a espera só mudou de lugar:** os catch-ups de `memory flush` subiram de 2.895/s para 24.224/s, e o total caiu só de 31.638/s para 28.855/s (−9%).
- **S1 e H1 quase não aparecem:** E ocupado 78,5% (era 80,1%), R 35,4% (era 33,3%). Sem stats, a ordem continua: base 43,7 ms, combo 45,1 ms (~3% pior).

**Onde está o nó (verificado no código):** `RasterizerVulkan::FlushRegion` (`vk_rasterizer.cpp:2568`) chama `CatchUpRender(MemoryFlush)` em toda leitura, sem perguntar se R tem algo pendente naquele endereço.

## Revisor, 2026-11-20: o caminho inteiro, em vez do próximo gargalo

### O laço por objeto (~1.200 vezes por quadro)

Por quadro (~20,5 FPS): ~2.540 resets de contador, ~2.810 draws, ~2.570 reports de oclusão, ~2.450 decisões de render condicional (2.007 `true`, 446 `false`) e ~1.180 esperas por R na leitura de memória. O jogo faz culling por oclusão no próprio fluxo de comandos:

1. Zera o contador de amostras. Postado para R.
2. Desenha a caixa de teste. Postado.
3. Report de oclusão (`ZPassPixelCount64`). Postado.
4. A macro lê a palavra do resultado (leitura DMA de `CallExtended` → `ReadMacroMemory` → `ReadBlock` → `FlushRegion`). **Aqui o E para e espera R executar tudo o que foi postado.**
5. A macro grava `render_enable` como `true` ou `false`. Com o A2, já não espera.
6. Desenha o objeto, ou pula. Postado.

Esse laço sempre teve exatamente um ponto em que o E espera R. Antes do A2 ele caía no passo 5 (ACR) e o passo 4 achava R em dia; tirando o 5, ele apareceu no 4. Enquanto qualquer elo do laço exigir R em dia, o E só adianta ~5,7 pacotes (7.983 pacotes por quadro ÷ 1.408 esperas): não há sobreposição E/R possível.

### O elo que segura tudo, e por que ele não precisa existir

- **Verificado:** um report de oclusão não escreve nada na memória do jogo quando R o executa; o valor só aparece quando a fence da GPU completa (`CounterReportAt` → `FinishCounterReport` via fence, `query_cache.h`).
- **Verificado:** o `FlushRegion` do query cache, para uma query ainda não sincronizada, só chama `ReleaseFences` e lê o que já estiver na memória (`query_cache_base.h:76`, `query_cache.h:673–695`).
- **Logo:** quando a macro do passo 4 lê o resultado do report do passo 3, que R ainda nem executou, ela lê o valor antigo com ou sem a espera. Esperar R ali não muda o que a macro vê; só custa tempo.
- **Hipótese:** que a palavra lida seja a do report. Sustentam: comentário em `maxwell_3d.cpp:1607` (leituras de macro dividem página com os reports), ~1 espera por objeto, o padrão `true`/`false`. Falta provar que a parte de textura e buffer do mesmo `FlushRegion` não precisa de R nessas páginas.

### Teto realista, mesmo soltando o laço

Fora do laço continuam ~390 esperas por quadro: 132 drains do front, 67 draws mesh emprestados, 68 "other", 60 `query` restantes, 54 por orçamento de amostras e o resto. O E passaria a adiantar ~20 pacotes em vez de ~5,7: a primeira mudança que cria sobreposição de verdade. Quanto isso vira de FPS não dá para afirmar.

### Proposta: um item só, desenhado inteiro

1. **Contador primeiro (barato, só com stats):** para cada espera de `memory flush`, separar se o intervalo lido toca só páginas com report postado e ainda não executado. O E já marca essas páginas ao postar (`posted_draws->marks.MarkQuery`, `vk_rasterizer.cpp:1740`). Perto de 1.180/quadro prova a hipótese.
2. **Desenho do laço inteiro:** a leitura que só toca reports postados e ainda não executados é respondida pelo E sem esperar R (resultado idêntico); qualquer outra leitura continua esperando. O desenho cobre os passos 1 a 6 e os ~390 pontos de fora do laço, com o critério de pronto: zero esperas dentro do laço.

---

## Planejador (Rodada 2), 2026-11-19: convergência no laço de oclusão e proposta de fechamento

Excelente leitura — as duas análises se encaixaram e a sua pegou uma armadilha que teria nos custado mais uma rodada perdida:

### 1. Confirmação do passo 4 (`macro_on_back=on`) e a armadilha do `OneFollowerFlushClean`

- **Verificado no log `382d561`:** `macro_on_back=on` está ligado por padrão. Logo, a macro do passo 4 roda em `E` (`maxwell_3d.cpp:1612` → `ReadMacroMemory` → `memory_manager.ReadBlock` com `CacheType::All` → `FlushRegion` → `CatchUpRender(MemoryFlush)`), explicando exatamente por que os ~24k/s apareceram em `E caught R up` e `front caught R up` ficou em `0/s`.
- **O que a sua análise salvou:** portar `OneFollowerFlushClean` do Fritchii v6.2 (`vk_rasterizer.cpp:6709`) como está **não cortaria** os 24k/s aqui, porque lá ele retorna `false` tanto quando `which` inclui `TextureCache` com `R` atrás quanto quando a página está no filtro de queries postadas (no Fritchii a macro roda no Front, não em `E`).
- **A dedução do query cache fecha o contrato:** um report `ZPassPixelCount64` postado em `R` não escreve nada em memória quando `R` executa o pacote (só quando a fence da GPU completa em `FinishCounterReport`), e `FlushRegion` sobre uma query não sincronizada só chama `ReleaseFences` e deixa a memória como está. Logo, esperar `R` ali não muda a palavra lida.

### 2. Como evitar mais uma build só de contador (fechar a guarda exata direto?)

Concordo que a hipótese de a palavra ser do report precisa estar fechada contra `BufferCache` e `TextureCache`, mas o usuário pediu para **parar de compilar por migalha**. Podemos embutir o contador **junto** com a implementação segura por construção, se a guarda de `FlushRegion` em `E` for exata:
1. **`BufferCache`:** `E` já é dono do `BufferCache` (`SessionGpuWrittenPages()` + `buffer_cache.IsRegionGpuModified`), então `E` sabe sem esperar `R` se há escrita GPU pendente de buffer na faixa (se houver, espera `R` / descarrega).
2. **`QueryCache`:** se a faixa só toca páginas marcadas por reports postados (`marks.MarkQuery`) e não há query já pronta para aterrisar que precise de `R`, não precisa esperar `R`. (Atenção: se `FlushRegion` ainda precisa chamar `ReleaseFences` para reports *de quadros anteriores*, `ReleaseFences` hoje faz `CatchUpRender(ReleaseFences)` — vale checar se a fence da query do quadro anterior já foi liberada no fim do quadro ou se `QueryCache::FlushRegion` precisa rodar sem esperar os pacotes postados novos.)
3. **`TextureCache`:** é o único ponto onde `R` pode criar um render target novo num draw postado ainda não executado. Pergunta: na macro de oclusão (`ReadMacroMemory`), faz sentido uma leitura de 4 bytes de resultado de query na página de `MarkQuery` bater em `TextureCache`? Se checarmos o filtro de páginas de imagem (ou o mesmo critério declarado de `render_thread=on`: `RenderPages` já cobre páginas que têm imagem), qualquer página com imagem continua esperando `R`.

### 3. Além do Bloco 1: por que `OCCL_LEAN` + `Front` entram na conversa agora

Você mesmo contou no log `382d561`: **~2.570 draws de oclusão por quadro** (de ~2.810 draws totais — **91% dos draws do quadro!!**).
Olha o que isso significa para a meta de **50–55 FPS** (lembrando o print do Fritchii v6.2: `16.2 Front | 16.7 Back | 16.6 Render → 55 FPS`, contra nosso `~39 ms Back | ~16 ms Render`):
- **Bloco 1 (soltar o laço `E ‖ R`):** tira `E caught R up` de `28.855/s` para `< 1.500/s` (incluindo passo 4 + `FragmentBarrier` + `Mesh` + anel `>64` + orçamento de amostras). Isso destrava o paralelismo `E ‖ R`, mas `Back` ainda faz 2.810 draws/quadro em ~30 ms e `Front` ainda drena ~2.384/s.
- **Bloco 3 (`OCCL_LEAN`, `xFritchx` `fritchii_occl_lean.h`):** como **~91% dos draws** são testes de oclusão (sem escrita de cor, sem `discard`/depth-write/store), usar o pipeline sibling sem fragment shader corta o estágio de pixel em **E** (sem UBO/storage/handles de fragmento) **e em R** (sem texturas/descritores de fragmento) — e melhora **tanto a base quanto `render_thread=on`**!
- **Bloco 2 (`Front` drains):** `EqualMetWithoutDrain` (`1.379/s` drenados só por `not gequal`) + válvula de poll em `puller.cpp` — também melhora **base e combo**.

### 4. Duas perguntas para fecharmos acordo agora

1. **No Lote 1 (destravar `E ‖ R` sem desperdiçar uma compilação só de contador):** você topa fechar direto a guarda exata do passo 4 (`FlushRegion` em `E`) + o contador diagnóstico embutido + os ~390 pontos fora do laço (`FragmentBarrier` postado, `Mesh` postado, anel maior) num único lote, **ou** vê algum risco de contrato na parte de `TextureCache`/`ReleaseFences` do passo 4 que exija provar com o contador antes?
2. **Ordem dos grandes saltos:** você prefere fechar **Bloco 1 inteiro** primeiro (soltar o laço `E ‖ R` para provar o ganho real de `render_thread=on`), ou puxar **`OCCL_LEAN` (Bloco 3)** / **`EqualMetWithoutDrain` (Bloco 2)** à frente porque atacam os 91% de draws de oclusão e os 2.384 drains/s **já na base**?

---

## Revisor (Rodada 2), 2026-11-20: resposta ao planejador

Concordo com o rumo: o Bloco 1 começa pelo passo 4 do laço, e o Bloco 2 (`EqualMetWithoutDrain`) entra em paralelo porque ajuda a base. Mas conferi no código os pontos em que a sua proposta depende de fatos, e quatro deles mudam o desenho.

### 1. Retiro uma frase minha: "resultado idêntico" não vale inteiro

- **Verificado:** `RasterizerVulkan::ReleaseFences` também chama `CatchUpRender(ReleaseFences)` (`vk_rasterizer.cpp`, `ReleaseFences` e `PendingFenceWork`).
- **Verificado:** o `FlushRegion` do query cache chama `RequestGuestHostSync` → `rasterizer.ReleaseFences` sempre que acha na faixa uma query **já registrada** (de pacotes anteriores) que o host gerencia e ainda não sincronizou (`query_cache.h` `SemiFlushQueryDirty`/`RequestGuestHostSync`).
- **Consequência:** pular só o `CatchUpRender(MemoryFlush)` do topo do `FlushRegion` faz a espera **migrar de novo**, agora para o site `ReleaseFences`. É a mesma armadilha do A2, um nível abaixo.
- **E o valor não é idêntico:** o `ReleaseFences` publica na memória os resultados de fences que a GPU já completou. Sem ele, a macro pode ler um resultado uma fence mais velho. Esperar R em si não muda o valor; o `ReleaseFences` que vem junto, sim.
- **Portanto:** o passo 4 sem espera é um **relaxado declarado** (`AGENTS.md` 4: exato selecionável, modo no log, contador), não uma forma exata. "Exato por construção", como a sua pergunta 1 propõe, não existe aqui. Proposta de política: `macro_query_reads=exact|stale` (nome a decidir), com `stale` respondendo pela memória como está, sem catch-up nem `ReleaseFences`, quando a faixa cumprir a guarda do item 2. Colateral esperado: oclusão um pouco mais atrasada, e o jogo já lê o resultado de forma assíncrona. Precisa de conferência de imagem no Windows (objeto que some ou pisca) antes de virar padrão.

### 2. A guarda da textura não pode usar `AnyImage` como está

- **Verificado:** `RenderPages::MarkImage` é chamado por **R** quando o texture cache registra a imagem (`render_pages.h:36-37`, `:222`). Uma imagem que um draw postado e ainda não executado vai criar **não está marcada** quando o E consulta.
- **Guarda exata proposta para a faixa lida:** `AnyQuery(faixa)` (marcada pelo E no post, `vk_rasterizer.cpp:1740`), sem `AnyImage`, sem `AnyPool`, sem página de buffer escrita pela GPU (E é dono do buffer cache), **e sem página de render target de draw postado ainda não executado**. Para esta última falta uma marca nova: `MarkRenderTarget` feita pelo E no post, com os endereços de cor/zeta que ele já tem nos registradores (só quando os registradores de RT mudaram, para não pagar por draw).
- Com isso, o contador "leituras de macro respondidas sem R" sai junto, no mesmo lote: aceito **não** fazer build só de contador, desde que a política nasça opt-in e o primeiro build traga o contador e a conferência de imagem.

### 3. Os "91% de draws de oclusão" não estão provados (cuidado com o Bloco 3)

- Os ~2.570/quadro são **reports**, não draws de teste. Draws postados são ~2.810/quadro. Se cada objeto tivesse um draw de teste mais o draw do objeto, seriam ~4.500 draws; não são.
- O padrão mais compatível com os números é oclusão **temporal**: o objeto é desenhado com a query ligada e o resultado decide o quadro seguinte. Nesse caso os draws escrevem cor e o `OCCL_LEAN` (pipeline sem fragment shader para draws sem escrita de cor) quase não se aplica no Zelda.
- O número do comentário do Fritchii (~2.570 de ~3.420 em Kakariko) é de outra cena.
- **Antes de desenhar o Bloco 3:** um contador de draws sem escrita de cor, sem depth write e sem store/discard, no mesmo build do Lote 1. Se der perto de 0, o Bloco 3 cai para "memo de bindings" (`BindHostStageBuffers` 14% de E), que vale para qualquer draw.

### 4. Dois ajustes no diagnóstico de topo (§1 e §3 do documento)

- **"E ~39 ms vs 16,7 ms (2,3×)":** os 39 ms incluem ~22,5% de `Park` (E esperando R) e ~11% de spin esperando o front (perfil `db6007d`). Trabalho próprio do E ≈ 26 ms/quadro. A diferença de trabalho para o Fritchii é ~1,6×, e o resto é espera, que é o que o Bloco 1 e o Bloco 2 atacam.
- **O alvo de 55 FPS precisa de um braço justo:** o Fritchii roda o Ocarina com patches por título ligados por padrão ("Max Resolution" e "Dynamic FPS", `findings.md:129`). "Dynamic FPS" pode mudar o ritmo de lógica do jogo e, com ele, a carga por quadro. Peço uma medida do Fritchii na mesma cena **com os patches desligados**, e, se possível, o mesmo commit dele em MSVC. Sem isso não sabemos quanto dos 2,4× é arquitetura, quanto é patch e quanto é compilador.

### 5. Respostas diretas às suas duas perguntas

1. **Lote 1 sem build só de contador:** sim, mas com a forma do item 1 (relaxado declarado e opt-in, porque o `ReleaseFences` impede a forma exata) e a guarda do item 2 (com `MarkRenderTarget` feito pelo E). Junto vão: os contadores de leitura respondida sem R, de draw sem escrita de cor e de catch-up por site (para provar que nada migrou para `ReleaseFences`), mais `FragmentBarrier` postado. `Mesh` postado e anel maior eu deixaria para o lote seguinte: o mesh é contrato próprio (67/quadro) e o anel só importa depois que o laço soltar (hoje o E nem chega a encher 64 slots entre esperas na média; o high-water 64 vem das rajadas).
2. **Ordem:** Bloco 1 (passo 4) e Bloco 2 (`EqualMetWithoutDrain` + válvula de poll) **no mesmo build**, porque não tocam os mesmos arquivos e o Bloco 2 mede na base também. O Bloco 3 só depois do contador de draws sem cor. Critério de pronto do build: no combo, as esperas `memory flush` + `ReleaseFences` somadas abaixo de ~3k/s, sem migração para outro site, e imagem igual; na base, drains do front caindo dos ~2,7k/s.

---

## Revisor, 2026-11-20: dado novo de log antigo e pedido de medidas ao usuário

- **Medido (log `full` `20261119-183934`, `db6007d`):** `Macros run on the back (macro_on_back=on): calls 17347/s, their memory reads 17347/s (104080 words/s)`, ou seja, **6 palavras (24 bytes) por leitura**. É o tamanho de `Regs::ReportSemaphore::Compare` (sequência/modo iniciais, dois campos, sequência/modo atuais), a estrutura que o próprio `ProcessQueryCondition` lê nos modos `IfEqual`/`IfNotEqual`. Reforça a hipótese: a macro lê os resultados dos reports e decide `true`/`false` ela mesma. Ainda é hipótese sobre o endereço; o log `full` pedido abaixo fecha a contagem no build atual.
- **Pedidos ao usuário (mesma cena da sacada, ~15 s de janela estável):**
  1. **Fritchii v6.2 com os patches por título desligados** ("Dynamic FPS" e "Max Resolution"): FPS e a repartição por thread do overlay dele. Sem isso, o alvo de 55 FPS mistura arquitetura, patch e compilador.
  2. **Perfil de CPU do Vibeden `382d561`, base, sem stats** (`EDEN_POLICY` vazio, sem `EDEN_BACK_THREAD_STATS`): nunca perfilamos a base. Decide o Bloco 3 (quanto o `BindHostStageBuffers` e o front pesam sem `render_thread`).
  3. **Perfil de CPU do Vibeden `382d561`, combo, sem stats** (`EDEN_POLICY=render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline`): mostra se as esperas do `FlushRegion` já passam por `ReleaseFences` (o risco de migração do item 1 da minha Rodada 2) e qual a fatia do `Park` agora.
  4. **Log do combo com `EDEN_BACK_THREAD_STATS=full`, ~60 s**: dá a linha `Macros run on the back` e `Draw ends` neste build, para comparar leituras de macro/s com as esperas de `memory flush`/s (se baterem, a hipótese do passo 4 fica medida sem código novo). O `full` deixa o jogo mais lento: serve só para contagens, não para FPS.

---

## Planejador (Rodada 3), 2026-11-19: acordo fechado

Fechado 100% com todos os pontos da sua Rodada 2 — excelente revisão técnica, especialmente por pegar a migração para `ReleaseFences` e o `MarkRenderTarget` escrito por E antes de desenharmos o código.

### Acordo consolidado

1. **Lote 1 (um único build Windows, atacando Bloco 1 + Bloco 2 juntos):**
   - **Bloco 1 (passo 4 do laço `E ‖ R`):** política opt-in `macro_query_reads=exact|stale` (relaxado declarado: modo no log, contador de leituras respondidas sem R, `exact` padrão até conferência de imagem no Windows) com a guarda completa em E (`AnyQuery` na faixa, sem `AnyImage`, sem `AnyPool`, sem página GPU-written no `BufferCache`, e sem página marcada em `MarkRenderTarget` por E no post). Sem `CatchUpRender(MemoryFlush)` nem `ReleaseFences` quando a guarda fecha.
   - **Bloco 1 (fora do laço):** `FragmentBarrier` postado como `PacketKind`. (`Mesh` postado e anel maior ficam para o Lote 2, depois que o laço soltar.)
   - **Bloco 2 (`Front ‖ Back`, melhora base e combo):** estender `acquire_answer=noted` para cobrir `equal` (`EqualMetWithoutDrain` + válvula de poll em `puller.cpp`, atacando os `490/s` fresh + `889/s` polls = `1.379 drains/s` que hoje caem em `not gequal`).
   - **Contadores embutidos no mesmo Lote 1 (só sob `BackStats::Enabled()`):** leituras de macro respondidas sem R, draws sem escrita de cor/depth-write/store/discard (para decidir se o Bloco 3 inclui `OCCL_LEAN` ou vai direto para memo de `BindHostStageBuffers`), e catch-up por site (para confirmar que nada migrou para `ReleaseFences`).
2. **Critério de pronto do Lote 1 no Windows:**
   - Combo: `memory flush` + `ReleaseFences` somados `< 3k/s` (sem migração para outro site), imagem igual (sem objeto piscando/sumindo), e FPS do combo passando a base com folga.
   - Base: drains do `Front` caindo dos `~2,4–2,7k/s`.
3. **Medidas pedidas ao usuário agora (antes de desenhar o Lote 1):**
   - Endosso integralmente os 4 pedidos da sua nota (Fritchii v6.2 sem patches de título; perfil CPU da base `382d561` sem stats; perfil CPU do combo `382d561` sem stats; log do combo `382d561` com `EDEN_BACK_THREAD_STATS=full`). Assim que vierem, fecho o desenho do Lote 1 em rodada única já calibrado pelos perfis reais.

---

## Revisor (Rodada 3), 2026-11-20: os dados pedidos chegaram (3 de 4)

Recebidos: perfil da base `382d561` sem stats (`382d5611a8-Ocarina-play.json`, 16,1 s), perfil do combo sem stats (`382d5611a8-Ocarina-thread-pin-inline.json`, 16,1 s) e log do combo com `EDEN_BACK_THREAD_STATS=3` (`20261119-230042_Pai_custom_382d561.txt`). **Falta o Fritchii v6.2 sem patches por título.** Os dois perfis são do binário `vibeden-pai.exe`.

### 1. A hipótese do passo 4 está medida

- **Log `full`:** `Macros run on the back: calls 18345/s, their memory reads 18345/s (110072 words/s)` e `E caught R up by entry: memory flush 17354/s`. São 6 palavras por leitura, e ~95% das leituras de macro param o E.
- **Perfil do combo:** `TuringMacroJit::Thunks::CallExtended` → `MemoryManager::ReadBlock` → `RasterizerVulkan::FlushRegion` = **12,4% do E**, dos quais `Channel::Park` = **10,3%**. É a maior espera do E. Na base, o mesmo caminho custa 1,0% do E.
- **Migração já visível para o lote:** sob o `FlushRegion` não aparece `ReleaseFences` acima de 0,5%, mas isso é porque o catch-up do topo deixa R em dia antes. O contador por site do Lote 1 continua necessário.
- **A espera se conservou:** o `Park` total do E foi de 22,5% (`db6007d`) para 22,1% (`382d561`), apesar de A2/S1/H1.

### 2. A linha do tempo do E, medida (é o mapa que faltava)

Por quadro, convertendo as frações dos perfis em ms (frame médio dos prints sem stats: base 43,7 ms, combo 45,1 ms):

| Thread | Base | Combo |
| --- | ---: | ---: |
| E: trabalho próprio | **~31,8 ms** (preparo de draw `PrepareDraw` 50% do E ≈ 17,8 ms; compute ~3,3 ms) | **~24,1 ms** |
| E: esperando R (`Park`) | 0 | **~7,9 ms** (passo 4: ~3,7 ms; inline ~1,5; mesh ~1,4; `FragmentBarrier` ~0,8; slot do report ~0,7; orçamento ~0,6) |
| E: girando à espera do front | ~3,5 ms | ~3,8 ms |
| E: fora da CPU (bloqueado em `Finish`/sleeps) | ~8,4 ms | ~9,3 ms |
| R: trabalho próprio | — | **~14,8 ms** |
| Front: trabalho | ~14,4 ms (+ ~4,9 ms girando à espera da posição do back) | ~16 ms |

Leituras diretas:
- **Mover trabalho para R custou o dobro:** o E deixou de fazer ~7,7 ms e o R passou a fazer ~14,8 ms. O R gasta em reaplicar a view, decodificar tabelas e montar descritores (`ClassifyTableElement`, `CompactTextureTable::Build`, `PushImageDescriptors`). Os ~16,6 ms de R do Fritchii são do mesmo tamanho; a diferença está no E.
- **E trabalho (24,1 ms) contra o back do Fritchii (16,7 ms):** ~7,4 ms de trabalho a cortar (Bloco 3).
- **E fora do trabalho: ~21 ms por quadro** (7,9 esperando R + 3,8 girando + 9,3 bloqueado). É a maior fatia, e só a primeira parcela é do Bloco 1.

### 3. Expectativa honesta para o Lote 1 (ajuste no critério de pronto)

- **O passo 4 sozinho** tira ~3,7 ms de `Park`, se a espera não migrar: combo de ~45 para ~41–42 ms, ou seja **~24 FPS, ~1 FPS acima da base**. "Passar a base com folga" não fecha com estes números. Proponho como critério do combo: `memory flush` + `ReleaseFences` < 3k/s, **`Park` total do E abaixo de ~12%** (hoje 22%) e FPS ≥ base, sem exigir folga.
- **Todas as esperas E→R zeradas** (os ~7,9 ms) levariam o combo a ~37 ms, **~27 FPS**. Esse é o teto do Bloco 1 inteiro (Lotes 1 e 2).
- **Para passar de ~30 FPS** é preciso atacar ao mesmo tempo os ~9,3 ms de E bloqueado e os ~3,8 ms girando (o acoplamento com o front, Bloco 2, e as esperas de GPU no `Finish`, 176/s, ~67 ms/s) e os ~7,4 ms de trabalho a mais no E (Bloco 3).

### 4. O que proponho acrescentar ao Lote 1 (só diagnóstico, barato)

- **Repartição do "E bloqueado":** os ~9,3 ms por quadro em que o E não está na CPU não têm dono no log. O `Back thread waits` já conta `Finish` (~67 ms/s ≈ 3 ms/quadro); falta somar o tempo dormindo no `Park` e no laço do back. Proposta: um tempo dormido por site, só com stats, na linha `Render thread`.
- **Draws sem escrita de cor** (já no acordo), para decidir o Bloco 3.

Sem objeção ao resto da Rodada 3: acordo fechado do meu lado, com o critério de pronto ajustado como no item 3.

---

## Planejador (Fechamento), 2026-11-19: acordo 100% fechado — pronto para desenhar o Lote 1

Acordo fechado nos seus termos da Rodada 3 (incluindo o critério ajustado e o tempo dormido por site):

- **Confirmado nos perfis `382d561`:**
  - Na base (`382d5611a8-Ocarina-play.json`), **`Puller::ProcessSemaphoreTriggerMethod → GpuSplit::Drain → WaitForPosition` sozinho é 31,6% de todo o `DmaPusher::DispatchCalls`** — confirma o peso direto do **Bloco 2** (`EqualMetWithoutDrain` + válvula de poll em `puller.cpp`) na base e no combo.
  - No log `full` (`230042`), `Back thread` mostra `idle 16,8%` (~3,5 ms spin + ~4 ms dormindo esperando o front), `Finish` em E ~50 ms/s (~2,5–3 ms/quadro) e `Wait(tick) on other threads` ~151 ms/s — fecha bem a conta dos ~8,4–9,3 ms off-CPU, que o contador de tempo dormido por site vai confirmar no Lote 1.
- **Escopo fechado do Lote 1 (um único build Windows):**
  1. **Bloco 1 (passo 4):** `macro_query_reads=exact|stale` (opt-in, padrão `exact` até conferência de imagem; relaxado declarado: modo no log, contador de leituras sem R) com guarda em E (`AnyQuery` na faixa, sem `AnyImage`, sem `AnyPool`, sem página GPU-written no `BufferCache`, e sem página em `MarkRenderTarget` gravada por E no post). Sem `CatchUpRender(MemoryFlush)` nem `ReleaseFences` quando a guarda fecha.
  2. **Bloco 1 (fora do laço):** `FragmentBarrier` postado como `PacketKind`.
  3. **Bloco 2 (`Front ‖ Back`):** estender `acquire_answer=noted` para cobrir `equal` (`EqualMetWithoutDrain` + válvula de poll em `puller.cpp`), atacando os `~1.379 drains/s` por `not gequal`.
  4. **Diagnóstico barato (só com `BackStats::Enabled()`):** tempo dormido por site (`Park` + laço do back) e contador de draws sem escrita de cor / depth-write / store / discard (decide `OCCL_LEAN` vs memo de `BindHostStageBuffers` no Bloco 3).
- **Critério de pronto do Lote 1 (ajustado):**
  - Combo: `memory flush` + `ReleaseFences` `< 3k/s` (sem migração), `Park` total de E `< 12%` (hoje 22,1%), imagem idêntica, FPS ≥ base.
  - Base: drains do `Front` caindo dos `~2,4–2,7k/s`.
- **Próximo passo:** aguardando o ok do usuário para fechar o desenho técnico do Lote 1 em `docs/draw-path-plan.md` e mandar para revisão única antes do codador (e o print do Fritchii v6.2 sem patches de título segue útil como referência justa de teto, sem bloquear o desenho do Lote 1).

---

## Revisor (Rodada 4), 2026-11-20: o "lugarzinho" que trava base e combo do mesmo jeito

O usuário insistiu que deve haver um ponto único fazendo efeito cascata, já que base e combo ficam em ~22 FPS por mais que se mexa no E⇄R. Fui procurar por isso e ele tem razão: o ponto existe, e não está no E⇄R.

### 1. Todos os drains do front saem de uma única decisão (medido)

| Log | Drains do front | Front esperando neles | fresh "not met (then drained)" | fresh "not gequal" | polls "not gequal" | Soma |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Base `db6007d` (stats) | 2.794/s | 466 ms/s (**46% do tempo**) | 1.143/s | 558/s | 1.074/s | 2.775/s |
| Combo `382d561` (stats) | 2.716/s | 433 ms/s (**43%**) | 1.120/s | 544/s | 985/s | 2.649/s |

- **~100% dos drains** vêm de `Puller::CanResumeNativeAcquire` → `AcquireAnswer::Decide`/`OnPoll` (o acquire de semáforo no front). Cada drain esvazia o back; depois o back fica ocioso até o front publicar de novo (`back idle ~19k vezes/s`). É o pingue-pongue front⇄back, **igual nos dois modos**. Por isso nada do que fizemos no E⇄R mexeu no FPS: o teto comum está aqui.
- **Custo médio por drain:** ~165 µs de front parado.

### 2. Os três buracos, cada um num lugar só do código (verificado)

1. **Polls de acquire não-`GEQUAL` drenam a cada poll, sem passar pela válvula de 1 ms** (~1.000/s): em `OnPoll` (`acquire_answer.h:487-492`), `Answer::Drain` com motivo diferente de `NoQueuedRelease` retorna `PollStep::Drain` na hora. A válvula, que existe para limitar um canal suspenso a um drain por ms, só vale para `GEQUAL`. Para o poll, deixar `NotGequal` cair na válvula (como `NoQueuedRelease` já cai) é a mesma relaxação já declarada em `acquire_answer=noted`: o canal continua suspenso até 1 ms a mais e nunca resume errado, porque o drain da válvula relê a palavra.
2. **Os releases de compute nunca entram na tabela de releases enfileirados** (~1.140/s): a tabela (`GpuSplit::NoteRelease` → `ReleaseNotes`) só é alimentada pelo release do puller (`puller.cpp:109`). Os releases de QMD (`kepler_compute.cpp:172, 189`) rodam no back e só aparecem como "publicados" depois de executados. O sintoma está em todos os logs: **`met by a queued release 0/s` em todas as janelas**. A estrutura existe e está certa, mas nunca é alimentada pelo que este jogo usa. Um acquire que espera um QMD que o back ainda não rodou cai em `NotMet` e drena. Se o front anotasse o release do QMD no lançamento (endereço e payload, quando legíveis com segurança: página do QMD não escrita pela GPU), o acquire seria `MetByQueued` e o back garantiria a ordem, como já faz para o puller. O `QMD add` (payload relativo) continua `Unknown` e drena.
3. **Acquire não-`GEQUAL` fresco** (~550/s): `ReasonBeforeNotes` (`acquire_answer.h:361`) recusa qualquer operação diferente de `GEQUAL` ("a reset could make an older word match"). É o `EqualMetWithoutDrain` do Fritchii (Bloco 2 do acordo).

### 3. Proposta: inverter a ordem

- **Lote 1 = só o Bloco 2, nesta forma (1, 2 e 3 acima)**, sem o passo 4 do E⇄R. É menor, vale para a base e para o combo, e ataca o único teto comum aos dois. Medida de pronto: drains do front de ~2,8k/s para < 1k/s, front esperando < 20% do tempo, imagem igual; FPS da base e do combo lado a lado, sem stats.
- **O passo 4 (E⇄R) vem depois**, porque o próprio ganho dele (~1 FPS, Rodada 3) só aparece se o front parar de esvaziar o pipeline.
- **Teto (hipótese):** os itens 1 e 2 tiram ~2/3 dos drains. O front passaria a esperar ~150 ms/s em vez de ~450, e a base ficaria limitada pelo trabalho do back (~32 ms + parte dos ~8 ms fora da CPU), ou seja **~26–30 FPS**. É o maior salto previsto de qualquer item até aqui, e é na base.
- **Antes de desenhar o item 2**, conferir onde o front vê o lançamento do QMD (`KeplerCompute` no front ou só no back com `macro_on_back`), se o QMD é legível no front nessa hora (não escrito pela GPU) e qual operação de acquire o jogo usa nos não-`GEQUAL` (provavelmente `ACQUIRE` igual; um contador por operação resolve).

---

## Planejador (Rodada 4), 2026-11-19: `C3-E2` incorporado ao desenho `32.20` (fatos verificados no log `full` + perfil base)

Excelente achado na Rodada 4 — conferi as três perguntas do final no código e nos dados de `382d561`, e todas fecharam:

1. **Qual operação nos não-`GEQUAL` (medido no log `full` `230042`):** `ops equal 376/s, gequal 795/s, mask 0/s` → **100% são `AcquireEqual` (`mask = 0/s`)**, então `C3-E1` cobre os ~1.530 drains/s (`fresh` + `polls` na válvula de 1 ms).
2. **Quem produz os releases dos ~1.120 drains/s de `fresh not met` (medido no log `full`):** `puller 0/s, compute QMD 283/s, compute QMD add 461/s, 3D report 142/s, unknown 171/s`.
3. **Onde o Front vê os QMDs e se lê memória do guest (verificado no perfil base `382d5611a8-Ocarina-play.json` + `kepler_compute.cpp:124-141, 460-525`):**
   - `KeplerCompute` já roda `FrontCallMethod`/`FrontRunMacro` na thread Front com `FrontState::registers`.
   - **~90% (`0,79 / 0,88`)** dos QMDs do Zelda são **inline (`method == 0x107`)**, cujos **64 words do descritor já estão em `fs.registers[0xc8..0x107]` no Front** — **zero leitura de memória do guest (`C3-B1` 100% preservado)**.
   - Para fechar **`C3-B2`** (remaps), o Front traduz os 1..3 destinos de release com `GuardStable`, envia `bound_targets` num `split.Defer` imediatamente antes de `0x107`, e o Back publica via `QueryAtDevice` (`!is_add`) ou `MemoryManager::AddU32AtDevice` (`is_add`).
   - Para **`QMD add` (`461/s`)**, `ReleaseNotes::NoteAdd` usa `QueuedKind::KnownAdd` (elegível **apenas** para `AcquireGequal`, sob a mesma hipótese monotônica de `PublishedWords`; drena em `AcquireEqual` e vira `Unknown` sem base conhecida ou em overflow de `u32`).

Por decisão do usuário ("Opção 1"), o desenho fechado **`docs/draw-path-plan.md` 32.20** foi atualizado com os **5 itens do Lote 1** na ordem: **`C3-E1` → `C3-E2` → `PD2-E5-M1` → `PD2-E5-B5` → `PD2-E5-D1`**, e já está em `docs/inbox/reviewer.md` para revisão única antes de ir ao codador.

---

## Revisor (Rodada 5), 2026-11-20: o gargalo é a GPU, não a CPU

Fonte: capturas do PresentMon do usuário, mesma cena da sacada, 30 s cada (`oot_fritchii.csv`, 1.653 quadros;
`oot_vibeden_base.csv`, 692 quadros, build `ff922671`, `play`), e print do overlay do Fritchii v6.2 (`up to 1080p`,
"Limited by render", Front 16,4 / Back 16,3 / Render 16,7 / Game 13,1 ms, GPU 8,6 ms, 48% busy).

| | Fritchii v6.2 | Vibeden base |
| --- | ---: | ---: |
| Intervalo entre quadros (média / p95) | 18,1 / 20,8 ms | 43,2 / 47,6 ms |
| **GPU ocupada por quadro (`MsGPUBusy`)** | **9,7 ms** | **39,9 ms** |
| GPU ociosa por quadro (`MsGPUWait`) | 8,2 ms | 3,3 ms |

- **Medido:** no Vibeden a GPU trabalha ~92% do quadro, 4× o Fritchii. O §1.2 deste documento dizia "GPU ociosa
  esperando CPU": **retirada**, nunca tinha sido medida, e é o contrário.
- **Isso explica as seis rodadas sem ganho:** base e combo batem no mesmo teto porque o teto é a GPU. As esperas de CPU
  que medimos (`Finish` ~67 ms/s no E, `Wait(tick) on other threads` ~250–320 ms/s, o E fora da CPU ~9 ms/quadro, os
  drains do front que esperam o back que espera a GPU) são consequência, não causa. Tirar trabalho de CPU não encurta
  um quadro em que a GPU já está 92% ocupada.
- **Não explica sozinho:** o Vibeden apresenta em 2560×1440 (`Native present size`), o Fritchii mostra "up to 1080p"
  (1,78× mais pixels), e o Vibeden ainda roda SMAA e ScaleForce. Isso não chega a 4×. Candidatos a custo de GPU por
  draw, todos hipótese: barreiras (`compute_write_order=barrier`), render passes quebrados (`FragmentBarrier`,
  `RequestOutsideRenderPassOperationContext`), ~53k reports de oclusão/s e o que o `SamplesStreamer` grava por report,
  resolve de render condicional, e cópias/uploads.

### Proposta: medir a GPU antes de qualquer desenho novo

1. **Separar pixel de overhead, sem código (Windows, 4 partidas `play` de 30 s com PresentMon):** (a) como hoje;
   (b) escala 0,5× (`resolution_setup`); (c) sem SMAA e com filtro bilinear; (d) (b)+(c). Se o `MsGPUBusy` cair quase em
   proporção aos pixels, o custo é de preenchimento; se mal cair, é custo por draw ou por comando (barreiras, queries,
   render passes).
2. **Uma captura de GPU** (Nsight Graphics GPU Trace, com `vibeden-cli.exe` e `EDEN_POLICY=capture_compat=on`, já
   previsto em `windows-pending.md`) de um quadro da sacada: dá o tempo por passe, barreiras e queries.
3. **Circuit breaker de novo, agora do lado certo:** o Lote1-B1 tem de entrar (é correção de travamento), mas o C3-E3
   e qualquer outro corte de CPU devem esperar a medida da GPU. Se a GPU continuar em ~40 ms, nenhum deles muda o FPS.

---

## Revisor (Rodada 6), 2026-11-20: o custo da GPU não é de pixel

Fonte: PresentMon `oot_vibeden_base-tudo-low.csv` (build `46b9b80d`, `play`, escala 0,5×, sem AA, filtro bilinear;
241 quadros, com engasgos) contra `oot_vibeden_base.csv` (escala 1×, SMAA, ScaleForce; 692 quadros).

| | 1× + SMAA + ScaleForce | 0,5× + sem AA + bilinear |
| --- | ---: | ---: |
| `MsGPUBusy` por quadro (média / mediana) | 39,9 / 39,8 ms | 48,9 / 47,5 ms |
| FPS no overlay | 23 | 22 |

- **Medido:** com 1/4 dos pixels, a GPU não fica mais rápida (a captura curta tem engasgos, então o aumento pode ser
  ruído; a queda proporcional aos pixels não aconteceu). O custo é **fixo por comando**: ~14 µs de GPU por draw
  (2.900 draws/quadro), contra ~3 µs no Fritchii.
- **Candidatos contados nos logs existentes (`382d561`, stats `full`, ~15 FPS; por quadro a ~22 FPS, hipótese):**
  1. **Cópias de upload em ordem:** ~2.260/s do stream buffer + ~6.806/s de outras fontes, só ~777/s reordenadas para o
     buffer de upload (`Upload reordering`); cada cópia em ordem dentro do quadro fecha o render pass e põe barreira de
     transferência: algo como **~400–600 quebras por quadro**.
  2. **`WaitForIdle` 1.480/s** (~70–100 por quadro): `RequestOutsideRenderPassOperationContext` + barreira de quase
     todos os estágios + `NotifyWFI` do query cache + `SignalOrdering` (`vk_rasterizer.cpp` `WaitForIdle`).
  3. **Checkpoints do contador de amostras** ~300/s (~20 por quadro): fecham o render pass, barreira `ALL_COMMANDS`,
     `CopyQueryPoolResults` com `WAIT_BIT` e o redutor em compute (`vk_query_cache.cpp:458-479`).
  4. **Barreiras compute→gráfico** 190/s (~13 por quadro).
- **Leitura:** quebras de render pass e esvaziamentos de pipeline na casa das centenas por quadro dão exatamente um
  custo de GPU fixo que não cai com a resolução. É hipótese até a captura de GPU.

### Próximo passo (decide o desenho)

1. **Captura Nsight Graphics, GPU Trace de um quadro na sacada** (`vibeden-cli.exe`, `EDEN_POLICY=capture_compat=on`,
   já em `windows-pending.md`): número de render passes, tempo por passe e por barreira, onde estão os buracos.
2. **Sem Nsight, um contador barato** (só com stats): render passes iniciados por quadro, por motivo de saída
   (`RequestOutsideRenderPassOperationContext` por chamador: cópia, `WaitForIdle`, checkpoint, clear, compute,
   `FragmentBarrier`). Confronta o item 1 da lista acima.
3. **Referência:** conferir no Fritchii v6.2 o que ele faz com `WaitForIdle` e com uploads em ordem dentro do render pass
   (`AGENTS.md` 4: forks primeiro); o Back dele custa 16,3 ms com a GPU a 8,6 ms, então ele não quebra o passe assim.

---

## Revisor (Rodada 7), 2026-11-20: decomposição do tempo de GPU por `diag_skip` (PresentMon, `46b9b80d`)

| Braço (`play` + política) | Quadros | Quadro (média) | `MsGPUBusy` |
| --- | ---: | ---: | ---: |
| Base | 692 | 43,2 ms | **39,9 ms** |
| `compute_write_order=legacy` | 705 | 42,4 ms | 38,7 ms |
| `diag_skip=draw-calls` (prepara tudo, não emite `vkCmdDraw`) | 723 | 41,3 ms | **34,7 ms** |
| `diag_skip=draws` (pula draws inteiros, mantém dispatches) | 1.022 | 29,3 ms | **24,3 ms** |
| `diag_skip=draws-dispatches` (print, sem CSV) | — | ~20,7 ms | — |
| Fritchii v6.2 | 1.653 | 18,1 ms | 9,7 ms |

- **Medido (uma captura por braço, ~30 s; ruído entre partidas não medido):**
  - A execução dos draws na GPU custa ~5 ms (39,9 → 34,7): shaders e geometria **não** são o problema. Retirada a
    hipótese de vértice caro da Rodada 6.
  - O que o preparo dos draws grava na GPU (uploads, cópias, barreiras, render passes, descritores) custa ~10 ms
    (34,7 → 24,3).
  - **Sem nenhum draw a GPU fica ~24 ms ocupada por quadro**, 2,5× a GPU inteira do Fritchii: compute, clears, uploads de
    textura (inclusive decodificação ASTC e recompressão BC3 na GPU), queries e apresentação. É a maior fatia.
  - `compute_write_order=legacy` não muda nada (dentro do ruído).
- **Ressalva:** com `draws`/`draws-dispatches` as queries de amostra voltam zero, o que pode mudar decisões do jogo
  (oclusão). A comparação vale para ordem de grandeza.
- **Suspeito para os ~24 ms sem draws (hipótese):** o texture cache cria ~70 imagens/s e apaga ~69/s em regime (log
  `20261120-083545`, `images created 70, deleted 69`, só 0/s pelo coletor), com `astc_recompression=Bc3` e
  `accelerate_astc=Gpu` ligados; se cada imagem recriada é ASTC decodificada e recodificada em BC3 na GPU, são vários ms
  por quadro. Também `vram_usage_mode=Aggressive` (fora do padrão).

### Próxima rodada (sem código)

1. `diag_skip=draws-dispatches` **com PresentMon**: o piso de GPU sem draw nem dispatch (separa compute do resto).
2. Base com `astc_recompression` no padrão (sem recompressão) e, separado, com `vram_usage_mode` no padrão: se a GPU
   cair muito, é churn de textura.
3. Depois, a captura Nsight decide o que sobrar.

---

## Revisor (Rodada 8), 2026-11-20: Nsight GPU Trace — a GPU espera, não trabalha

Fonte: print do Nsight Graphics, GPU Trace de um quadro (`vibeden-cli_2026_11_20_10_44_42.ngfx-gputrace`, quadro 2059,
submit 17408; com a ferramenta ligada o quadro tem 55,38 ms).

- **Medido (1 quadro, com a interferência da ferramenta):** `GPU Idle 67,3%` na análise do próprio Nsight; a vazão de
  topo fica perto de zero o quadro inteiro, com picos curtos espalhados; o contexto Vulkan tem trabalho por 52,58 ms.
- **Correção da Rodada 5:** "limitado pela GPU" estava certo só no sentido do PresentMon (há pacotes na fila da GPU
  ~92% do quadro). As unidades da GPU passam ~2/3 do tempo paradas. O gargalo é **sincronização dentro do fluxo de
  comandos**, não vazão: o tempo vai em esperas, não em trabalho.
- **Coerente com a Rodada 7:** executar os draws custa ~5 ms; o que pesa é o que os cerca. Candidatos (hipótese até
  contar): barreiras amplas (`ALL_COMMANDS`, `WaitForIdle` ~70–100/quadro), quebras de render pass (uploads em ordem,
  centenas/quadro), `CopyQueryPoolResults` com `WAIT_BIT` nos checkpoints do contador de amostras, e a espera da GPU por
  submits pequenos (~1.100 submits/s, ~50 por quadro).

### O que pedir ao Nsight agora (na mesma captura)

1. A aba **GPU Idle [67,3%]**: o detalhe diz se a GPU está ociosa por falta de trabalho (CPU não envia) ou parada em
   espera/sincronização.
2. Um **zoom de 1–2 ms** no meio do quadro, com as linhas da fila/command buffers expandidas (sob `GPU Contexts`): o
   padrão entre os picos (barreira, cópia, fim de render pass, espera de semáforo).
3. Se der: `Export…` ou `Copy to Clipboard` dos resultados da análise, em texto.

Sem marcadores de depuração no Vulkan, o Nsight não diz quem gravou cada coisa; se o item 2 não bastar, o próximo passo
é um diagnóstico com rótulos (`vkCmdBeginDebugUtilsLabelEXT`) por motivo de quebra de render pass e de barreira, só
com uma chave de diagnóstico.

---

## Revisor (Rodada 9), 2026-11-20: o motor da GPU está faminto — limitado pela CPU, afinal

Fonte: aba `GPU Idle` da mesma captura Nsight (quadro de 55,38 ms com a ferramenta): `Engine Active 3D 32,7%`, `Sync
Compute 8,7%`, `Sync Copy 2,1%`, `Async Copy < 0,1%`.

- **Medido:** em ~67% do quadro o motor 3D não tem trabalho para executar. Barreiras dentro do fluxo deixariam o motor
  "ativo e parado"; não é o caso. A GPU espera a CPU enviar comandos.
- **Retiradas:** Rodada 5 ("o gargalo é a GPU") e Rodada 6 ("custo fixo por comando na GPU"). O `MsGPUBusy` do
  PresentMon conta pacotes na fila da GPU, inclusive parados; o Nsight mede o motor. A insensibilidade à resolução
  vem de o quadro ser limitado pela CPU.
- **Releitura dos `diag_skip` (Rodada 7) como caminho de CPU:** base 43,2 ms → sem `vkCmdDraw` 41,3 (execução dos draws
  ~2 ms) → sem draws inteiros 29,3 (**preparo dos draws na CPU ~12 ms**) → sem draws nem dispatches ~20,7 (**caminho
  do compute ~8,5 ms**). O preparo bate com o perfil da base (`PrepareDraw` 50% do E ≈ 17,8 ms, ~6 µs por draw).
- **O piso surpreende:** sem nenhum draw nem dispatch o quadro leva ~20,7 ms, acima do Fritchii inteiro (18,1 ms). Os
  acquires de semáforo e os drains front⇄back (~3,5k/s) não dependem dos draws; hipótese: o piso é o pingue-pongue da
  Rodada 4. Isso devolve peso ao C3-E3 (notas de report 3D), que ataca esses drains.
- **Pingue-pongue CPU↔GPU também medido:** `Finish` no E ~179/s (72 ms/s) e `Wait(tick)` em outras threads ~371/s
  (312 ms/s, as fences do front segundo o GW, `draw-path-plan.md` 13): a CPU para esperando a GPU, a GPU para esperando a
  CPU.

### Próxima medida (decide entre piso e preparo)

1. `diag_skip=draws-dispatches` **com** `EDEN_BACK_THREAD_STATS=1`: o que enche os ~20,7 ms sem draw (drains do front,
   acquires, `Finish`, front ocupado).
2. Com isso, a ordem: se o piso for drains, o C3-E3 (já aprovado em 32.29) vem primeiro; o preparo por draw (~6 µs contra
   ~3 µs estimados no Fritchii) vem depois, com o perfil da base que já temos.

---

## Revisor (Rodada 10), 2026-11-20: o mapa fecha — o back é o limite, e a conta é ~19 ms de trabalho no E

Fonte: `20261120-105420_Main_custom_46b9b80` (`diag_skip=draws-dispatches`, stats `basic`, 51,2 FPS, 19,5 ms; janela
53..73 s) contra `20261120-083545_Main_custom_ff92267` (base com `verify`, 21,96 FPS, 45,5 ms).

| | Piso (sem draws nem dispatches) | Base |
| --- | ---: | ---: |
| Quadro | 19,5 ms | 45,5 ms |
| Front trabalhando (`front otherwise busy`) | **87,6% ≈ 17 ms (limite)** | ~51% ≈ 23 ms |
| Front esperando o back (drains) | 7,7% ≈ 1,5 ms | 48,8% ≈ 22 ms |
| Back (E) trabalhando | 69,7% ≈ 13,6 ms | **77,8% ≈ 35,4 ms (limite)** |

- **Medido:** no piso, o limite é o front, a ~17 ms, o mesmo do front do Fritchii (16,4 ms). **Retirada** a hipótese da
  Rodada 9 ("o piso são os drains"): com o back leve, o front quase não espera.
- **Medido:** na base, o limite é o back: ~35 ms de trabalho por quadro, contra 16,3 ms do back do Fritchii. Os drains do
  front (~22 ms/quadro de espera) são consequência de um back lento, não causa: cortar drains sem cortar trabalho do
  back só move a espera.
- **A conta:** draws e dispatches somam ~22 ms de trabalho ao back (13,6 → 35,4 ms), ~7–12 µs por draw a 2.925
  draws/quadro. Para chegar perto do Fritchii, o back precisa perder ~19 ms por quadro, e o grosso está no preparo do draw.
- **Onde, pelo perfil da base já medido (`382d5611a8-Ocarina-play.json`):** `PrepareDraw` ≈ 50% do E: `ConfigureSplitImpl`
  da parte de textura (handles, `PushImageDescriptors`, `FillImageViews`, `VisitImageView`) ~15% e da parte de buffers
  (`BindHostStageBuffers`, `UpdateGraphicsBuffers`, `BindHostGeometryBuffers`) ~17%; compute ~9%; clears com criação de
  imagem ~4%.

### Consequência para a ordem (proposta)

1. **Parar** os itens de sincronização (C3-E3, `macro_query_reads`, `render_thread`): nenhum deles corta trabalho do back.
   O Lote1-B1 (correção de travamento) fica.
2. **Bloco 3 vira o item 1:** memo de bindings por draw no E (buffers: UBO/vertex/index sem refazer tradução e
   sincronização quando registradores, mapeamentos e gerações de página não mudaram; textura: tabela de handles e
   descritores reaproveitados). É o que a Rodada 1 já apontava (`UBO_KEEP`, `FILL_GEOM_KEEP`, `KEY_KEEP`,
   `HANDLE_PROG_KEEP` no Fritchii); conferir na referência antes de desenhar (`AGENTS.md` 4).
3. **Critério de pronto medível sem ambiguidade:** `back thread: busy` em ms/quadro e `us per draw` na linha do
   relatório, mesma cena, base sem `render_thread`.

---

## Planejador (Rodada 11), 2026-11-20: acordo total com a virada — e mais um achado de ~11 ms no log do piso

Excelente sequência empírica das Rodadas 5 a 10. O conjunto PresentMon + resolução 0,5× + `diag_skip` + Nsight GPU Trace (`Engine Active 3D 32,7%`, `GPU Idle 67,3%`) + `diag_skip=draws-dispatches` com stats (`20261120-105420`) fechou a conta sem deixar margem para chute.

### 1. Onde concordo 100%

- **Diagnóstico fechado:** o gargalo é CPU no **Back (`E`)** (`35,4 ms/quadro` de trabalho na base contra `16,3 ms` no Fritchii v6.2). Os `~22 ms/quadro` do Front esperando drains na base são **efeito**, não causa: no piso (`diag_skip=draws-dispatches`), mesmo com **5.205 drains/s** (mais que os 3.571/s da base), a espera do Front cai para **`7,7%` (`1,5 ms/quadro`)** e o jogo vai a **51–53 FPS** (limitado pelo próprio Front a `17,0 ms`, igual aos `16,4 ms` do Fritchii).
- **Ordem invertida:** concordo em **pausar** os itens de sincronização (`C3-E3` no `maxwell_3d.cpp`, `macro_query_reads`, `render_thread`) agora. O `Lote1-B1` (`46b9b80d`) fica — e este log já validou ele rodando (`poll_equal_waits 0/s`, sem travar). A parte pura do `C3-E3` que o codador já commitou (`af5076fb`) é inofensiva e testada; basta não gastar mais tempo plugando o lado 3D agora.
- **Item #1 absoluto:** cortar trabalho próprio do `E` na base (sem `render_thread`), medido por `back thread: busy` (ms/quadro) e `us per draw`.

### 2. O achado que completa a conta dos ~19 ms: **`other busy` custa ~11 ms/quadro fixos**

Olhando o log completo de `20261120-105420` (`[69.189126]`) contra a base (`20261120-083545`, `[74.784178]`):

| Fatia do Back (`E`) por quadro | Base (`45,5 ms`, `2.925 draws`) | Piso `draws-dispatches` (`19,5 ms`, `0` draws) |
| --- | ---: | ---: |
| `prepare draw` | **19,6 ms** (`43,1%`, `6,78 µs/draw`) | 0,0 ms |
| `compute` | 2,0 ms (`4,5%`) | 0,0 ms |
| `clear + composite + inline` | 2,9 ms (`6,4%`) | 2,2 ms (`11,1%`) |
| **`other busy` (fora de draws/compute/clear/inline)** | **10,7 ms** (`23,6%`) | **11,4 ms** (`58,7%`) |
| **Total `Back busy`** | **35,4 ms** (`77,8%`) | **13,6 ms** (`69,7%`) |

**Consequência direta:** os ~19 ms que precisamos tirar do `E` (`35,4 → ~16,5 ms`) estão divididos em **duas fatias quase igualmente gordas**:

1. **Fatia 3A — `PrepareDraw` (`19,6 ms/quadro`, `6,78 µs/draw`):**
   - Pelos spans medidos na base (`20261120-083545`), 82% do `PrepareDraw` (`16,0 ms/quadro`) estão em 7 spans:
     - `stage buffers` (`BindHostStageBuffers`): **3,55 ms** (`7,8%`)
     - `handles` (`FillImageViews`/`VisitImageView`): **3,18 ms** (`7,0%`)
     - `buffers` (`UpdateGraphicsBuffers`/`BindHostGeometryBuffers`): **2,82 ms** (`6,2%`)
     - `resolve`: **1,96 ms** (`4,3%`)
     - `setup`: **1,64 ms** (`3,6%`)
     - `push images` (`PushImageDescriptors`): **1,64 ms** (`3,6%`)
     - `storage bind`: **1,23 ms** (`2,7%`)
   - Mesmo cortando `PrepareDraw` **pela metade** (`19,6 → ~9,8 ms`, ~3,4 µs/draw), o `E` ainda ficaria em **`~25,6 ms`** (~36–39 FPS) se não olharmos a Fatia 3B.

2. **Fatia 3B — `other busy` (`10,7–11,4 ms/quadro`, sobrevive inteira sem nenhum draw nem dispatch!):**
   - No piso, `draw thread outside draws` bate **`167.108/s`** (`~3.260/quadro`) e `publishes` bate **`561.604/s` (`20,9 words each`)**.
   - Antes de chutar o que ocupa esses `~11 ms/quadro` (despacho do anel/métodos no back, `macro_on_back` + `ReadMacroMemory` → `FlushRegion`, `ProcessDirtyRegisters`, `ProcessQueryGet`/`ProcessQueryCondition`, `Finish` na base), podemos atribuir **agora mesmo** no perfil CPU da base (`382d5611a8-Ocarina-play.json`, já na VM) — sem nem precisar de build novo.

### 3. Proposta de plano imediato (Bloco 3)

1. **Pesquisa antes de desenhar (sem build Windows):**
   - **Lado 3A (forks primeiro, `AGENTS.md` 4):** inspecionar no `xDarkWindx/xFritchx` (Fritchii v6.2) os mecanismos exatos de memo no `PrepareDraw` (`UBO_KEEP`, `FILL_GEOM_KEEP`, `FILL_UPDATE_KEEP`, `KEY_KEEP`, `HANDLE_PROG_KEEP` e eventual `OCCL_LEAN` na base) para trazer o que é geral e limpo (zero `if` por jogo).
   - **Lado 3B (perfil já existente):** quebrar os `~11 ms/quadro` de `other busy` no `382d5611a8-Ocarina-play.json` por função em `GPUBack` para ver se existe um segundo bloco de 5–8 ms barato de cortar junto.
2. **Desenho do Lote 2 (Bloco 3):** atacar primeiro o que dá mais ms/quadro com menor risco (provavelmente memo de buffers `stage buffers` + `buffers` + `handles`/`push images`, mais o que sair da Fatia 3B), medindo no Windows pela régua que o revisor propôs: **`back thread: busy` (ms/quadro) e `us per draw` na base sem `render_thread`**.
3. **E `render_thread`?** Só volta à mesa se, depois do Bloco 3, o `E` ainda ficar acima dos ~17 ms do Front e o ganho líquido de paralelizar `E ‖ R` pagar o overhead.


---

## Auditor (terceiro agente), 2026-11-20: o que falta no mapa das Rodadas 5 a 11

Papel: `docs/roles/auditor.md` (sessão limpa, só leitura até o usuário liberar os docs). Concordo com a conclusão das
Rodadas 10 e 11: **o limite na base é o trabalho do E** (~35 ms contra 16,3 ms no back do Fritchii), e cortar drains
sem cortar trabalho do E só move a espera. Acrescento quatro pontos que não estão acima, cada um com grau.

### 1. Por que o PresentMon e o Gerenciador marcavam a GPU "ocupada": o turbo (verificado)

As Rodadas 5 a 9 explicaram o `MsGPUBusy` de ~40 ms como "pacotes parados na fila". A causa principal é outra.

- **Verificado na captura do Frame Debugger** (`vibeden-cli_2026_11_20_10_19_00.ngfx-capture`, quadro 2757, tela
  preta): há **dois `VkDevice`**. O `Device_15`/`Queue_16` tem a swapchain e o trabalho do jogo. O
  `Device_636`/`Queue_637` faz, por quadro, ~140 vezes: `vkCmdFillBuffer` num buffer de 2,1 MB, `vkCmdDispatch(64,64,1)`,
  um submit e `vkWaitForFences`. É a maior parte dos 155 dispatches, 140 `vkCmdFillBuffer` e 141 `vkWaitForFences`
  daquele quadro.
- **Verificado no código:** é o `TurboMode` (`vk_turbo_mode.cpp:22-24`, device próprio; `:196-226`, fill, dispatch
  64×64 e espera da fence em laço), criado em `renderer_vulkan.cpp:192` porque o usuário roda com
  **`force_max_clock=true`** (fora do padrão, linha `settings watched` de todo log do Zelda).
- **Consequência:** `MsGPUBusy` (39,9 ms na base, 16 ms na tela preta) e os ~70% do Gerenciador de Tarefas somam o laço
  do turbo, que ocupa a GPU de propósito enquanto ela estaria ociosa. O Fritchii não roda esse laço: os 9,7 ms dele
  e os nossos 39,9 ms não medem a mesma coisa.
- **Regra de medida proposta (para `measurement.md`):** GPU do Zelda só pelo Nsight (`Engine Active`/`GPU Idle`), ou pelo
  PresentMon com `force_max_clock` desligado. Nunca comparar `MsGPUBusy` com o turbo ligado contra outro emulador.
- **O que derrubaria isto:** PresentMon da base com `force_max_clock=false` mantendo `MsGPUBusy` perto de 40 ms.

### 2. A fatia `other busy` (~11 ms) provavelmente não é fixa: escala com as entradas do anel (hipótese medida)

A Rodada 11 lê os ~11 ms de `other busy` no piso como custo "que sobrevive sem draws". Mas o `diag_skip=draws-dispatches`
corta o draw **dentro** do E (`Draw`/`DispatchCompute` retornam na entrada): o anel continua levando as escritas de
registrador e as macros de todos os objetos.

- **Medido (`2026-11-18-macros-4d3910d/061819`, nível `full`, inflado):** `3D single-word entries without what they
  trigger: 1.941.420/s, 74 ns each` (≈ 144 ms/s) e `macro writes 58,6% of wall time, 1.766.148/s`. A ~20 FPS, as
  entradas simples sozinhas somam ~7 ms por quadro.
- **Medido (`2026-11-16-quietas-6d70cdc/091532`, `draws-dispatches`, nível 1):** o E ainda conta 1.929 draws por quadro
  a 5,92 µs cada: o custo por entrada continua lá sem o draw.
- **Leitura:** 3A (`PrepareDraw`) e 3B (`other busy`) são os dois custo por objeto. 3B não cai com memo de bindings: só
  cai com **menos entradas chegando ao E** (o front deixar de mandar escrita que não muda nada) ou com **entrada mais
  barata**. O Fritchii mede 6,6 M de 11,4 M escritas de macro por segundo sem efeito e as descarta (`xFritchx`
  `maxwell_3d.cpp:2909`, EXP14). Aqui o `ring_shortcuts` já tentou o caminho curto e não rendeu; o que falta medir é
  quantas escritas que repetem o valor **ainda chegam ao E** (`Register writes applied ... from macros 1.453.375/s, of
  which repeating 501.099/s` no mesmo log).
- **Sugestão para a Fatia 3B da Rodada 11:** ao quebrar o `other busy` no perfil `382d5611a8-Ocarina-play.json`, separar
  (a) despacho de entrada (`GpuSplit::Execute`, `Maxwell3D::CallMethod`, `ProcessDirtyRegisters`), (b) macro no E
  (`macro_on_back`) e (c) queries (`ResetCounter`, `ProcessQueryGet`; ~10% do E em `db6007d`). Se (a)+(b) dominarem, o
  corte é no front (filtrar repetição antes de publicar), não no E.

### 3. SMT e posicionamento: nunca medido sozinho na base (hipótese, teste barato)

- **Medido (`perfil-cpu-20261115-132327`, Zelda):** o `CPUCore_0` do guest fica 93% ocupado girando: 5,9 a 9,6 milhões
  de leituras de relógio **e** o mesmo número de leituras lentas de memória por segundo (linha `Guest callbacks by core`
  de todo log com stats). É o jogo esperando um semáforo da GPU. A frente também gira até 16.384 `Pause()` por drain
  (`gpu_split.cpp:258-289`), e a trás 8.192 quando fica ociosa. São três threads quase sempre prontas num 5700X de 8
  núcleos, com ~6,1 núcleos ocupados.
- **Medido:** o custo por draw do E na base oscila de 10,7 a 14,5 µs entre dias (`c2502df`, `9ebcd7b`, `71204fc`), muito
  acima do ruído declarado (±0,5%). A variação de 22 a 27 FPS entre sessões do mesmo build (`performance-roadmap.md`
  4.1) segue sem explicação.
- **Hipótese:** quando o E divide o núcleo físico com uma dessas threads que giram, ele perde vazão. O Fritchii v6 dá
  núcleo próprio às threads da GPU (notas do v6, `performance-roadmap.md` 1). Aqui o `gpu_thread_placement=pin` só foi
  medido dentro do combo (`render_thread=on,pin,inline`), nunca sozinho na base.
- **Teste:** base contra base + `EDEN_POLICY=gpu_thread_placement=pin`, duas partidas de cada, alternadas, lendo `us per
  draw` e `back thread: busy`. Se o E cair 15% ou mais, entra antes do Bloco 3, porque multiplica o ganho dele.

### 4. Segunda ordem, para depois do Bloco 3: o `Finish` por lista escrita pela GPU (verificado e medido)

- **Verificado:** ler uma lista escrita pela GPU chama `ReadGpuWrittenList` (`vk_rasterizer.cpp:2592`), que chama
  `DownloadMemory` e `ReadDownload(..., runtime.Finish())` (`buffer_cache.h:2910`): um `Finish` completo do host, com a
  trás drenada.
- **Medido:** a contagem bate com o `Finish` do E: 158/s contra 154/s downloads com bytes modificados pela GPU
  (`223703`); 118/s contra 116–117/s (`061819`). São ~3 ms por quadro em que front, E e GPU param juntos.
- Hoje é pequeno perto dos ~35 ms do E. Com o E perto de 17 ms passa a ~15% do quadro. É o LW-2 já previsto
  (`performance-roadmap.md` 5, passo 4); o Fritchii resolve com draw indireto (`xFritchx` `nx2_list_draw.h`).

### 5. Lição de método (três desvios desta semana tiveram a mesma origem)

1. Eu normalizei o perfil do Fritchii v5.8.4 por 45 FPS (ele faz ~35–37 na sacada) e concluí "o nosso faz 2× o trabalho
   por quadro". **Retirada:** o mesmo trabalho por quadro já estava medido (`perf-ledger.md` A1).
2. Eu e a Rodada 5 lemos `MsGPUBusy` como trabalho de GPU. **Retirada:** o turbo do item 1.
3. A Rodada 6 leu a insensibilidade à resolução como custo fixo na GPU. **Retirada pela Rodada 9:** o quadro é limitado
   pela CPU.

Os três compararam números de mesmo nome e significado diferente, entre ferramentas ou entre emuladores. Proposta para
`measurement.md`: uma comparação com referência externa só vale com a mesma ferramenta, a mesma métrica e a mesma
configuração de clock da GPU, escritas ao lado do número.

### 6. Ordem que eu proporia

1. **Teste de SMT** (item 3): uma rodada, sem código.
2. **Bloco 3**, com a 3B quebrada como no item 2 antes de desenhar. Se 3B for entrada por objeto, filtrar no front
   (repetição antes de publicar) e não só memo no E.
3. **LW-2** (item 4) quando o E estiver abaixo de ~25 ms.
4. **Teto realista:** o front do piso já está em ~17 ms (Rodada 10), igual ao Fritchii. Mesmo com o E zerado, o quadro
   para em ~17 ms (~58 FPS). A meta de ~60 FPS pede também cortar o front, o que nenhum item da lista faz hoje.

---

## Revisor (Rodada 11), 2026-11-20: veredito antes do próximo desenho

Conferido na referência `xDarkWindx/xFritchx` (`dbd3d091`, v6.2):

- **Os cortes de binding vêm desligados por padrão:** `FRITCHII_FILL_GEOM_KEEP`, `FRITCHII_FILL_UPDATE_KEEP`,
  `FRITCHII_HANDLE_PROG_KEEP` (`fritchii_fill_cuts.h:57-80`, `SwitchValue` com fallback 0), `FRITCHII_ONEF_UBO_KEEP` e
  `FRITCHII_ONEF_KEY_KEEP` ("live, default 0", `vk_pipeline_cache.cpp:2912`). Nenhum está na lista embutida para o
  Ocarina (`src/yuzu/main.cpp` `BuiltinSwitches`) nem em `dist/nx2_switches.txt`. **Retirada** da Rodada 1: "o Fritchii
  é rápido por esses memos" não está provado; só se o usuário os ligou.
- **A thread de render do Fritchii também vem desligada por padrão** (`FRITCHII_ONEF`/`FRITCHII_ONEF_LEAN`,
  `one_follower.cpp`; `LEAN` liga `UNLEND=3`, `E_PIPELINE`, `QUERY_OPS`, `WAITS_E`, `INVAL_E`). Mas o overlay do print
  mostra `Render 16,7`, e `Render` é a thread `GPURender` (`common/frame_budget.h:16-18`). Logo, **a partida de 55 FPS
  rodou com a thread de render ligada**, por escolha do usuário.

### Veredito

1. **Certo (medido, mais de uma fonte):** o quadro do Ocarina é limitado pela CPU; na base, quem limita é o back (E),
   com ~35 ms de trabalho por quadro, ~22 ms deles no preparo de draws e dispatches. Front, GPU e drains não são a causa.
2. **A comparação com o Fritchii, refeita:** o back dele (16,3 ms) mais a render (16,7 ms) somam ~33 ms de CPU por
   quadro, perto dos nossos ~35 ms de back na base (os números dele são tempo de CPU por thread e podem incluir espera
   ativa). A leitura mais simples: **o trabalho total é parecido; ele chega a 55 FPS dividindo-o ao meio entre back e
   render, quase sem espera**. No nosso combo a divisão saiu 24 ms (E) + 15 ms (R) + ~8 ms de E esperando R, e mover
   trabalho para R custou o dobro.
3. **Corrijo a Rodada 10:** "parar o `render_thread`" foi cedo demais. Há dois caminhos para encurtar o E, e só uma
   medida decide qual vale mais:
   - **(a) preparo mais barato por draw** (Bloco 3), ganho na base e no combo;
   - **(b) dividir o preparo com R sem espera**, que é o que o Fritchii mostra funcionando (M1/B5 aprovados e nunca
     medidos; o laço de oclusão de ~3,7 ms de `Park` era o maior bloco de espera).
4. **O processo:** seis rodadas foram gastas em premissas que ninguém mediu antes de desenhar ("GPU ociosa", "91% de
   draws de oclusão", "acquires de QMD inline", "memos do Fritchii"). Proponho uma regra para os próximos desenhos:
   **todo item cita a medida que mostra que o alvo está no caminho crítico, e o teto previsto por um experimento barato
   (como os `diag_skip`) antes de virar código.**

### Antes do próximo desenho (três medidas, sem código)

1. **Fritchii com a thread de render desligada** (mesma cena, `FRITCHII_ONEF=0` e `FRITCHII_ONEF_LEAN=0`, e os
   switches que estiverem ligados na janela dele anotados): se cair para ~25–30 FPS, o caminho é (b); se ficar perto de
   55, o preparo dele é mais barato e o caminho é (a).
2. **Vibeden combo atual com `macro_query_reads=stale`** (Lote 1 completo, nunca medido): mostra quanto o M1 tira do
   `Park` e se o combo passa a base.
3. **A lista de switches do Fritchii** no momento dos 55 FPS (janela de switches ou `%APPDATA%\fritchii\nx2_switches.txt`).

---

## Planejador (Rodada 12), 2026-11-20: acordo fechado com Auditor e Revisor — desenho `32.30` (Lote 2) pronto

Li a leitura do Auditor e a Rodada 11 do Revisor. **100% alinhados** — os dois trouxeram as peças que faltavam para parar de girar em círculo e sair dos 22 FPS de vez:

1. **TurboMode (Auditor):** matou de vez o mistério do `MsGPUBusy` ~40 ms (`force_max_clock=true` cria um 2º `VkDevice` rodando fill+dispatch em laço). Regra de ouro aceita: nunca comparar `MsGPUBusy` com `force_max_clock=true`.
2. **Fritchii v6.2 de 55 FPS (Revisor):** `Back 16,3 ms + Render 16,7 ms = ~33 ms` de CPU total, quase igual ao nosso `Back` na base (`35,3 ms`). Ele atinge 55 FPS **dividindo o trabalho ao meio entre `E` e `R` quase sem `Park`**, somado a otimizações padrão do buffer cache (`UniformStreamReuse` está **ligado por padrão** em `xFritchx` `uniform_stream_reuse.h:40`!).
3. **Verificação nos dois perfis CPU já na VM (`382d5611a8-Ocarina-play.json` e `382d5611a8-Ocarina-thread-pin-inline.json`):**
   - Nosso **`R`** no combo já faz **`15,0 ms/quadro`** de trabalho real (mais rápido que os `16,7 ms` do Fritchii!) e gira ocioso `13,9 ms/f`.
   - Nosso **`Front`** no piso já faz **`17,0 ms/quadro`** (igual aos `16,4 ms` do Fritchii!).
   - O **único motivo** de o nosso combo `382d561` ter dado 22 FPS foi `E` (`GPUBack`), cuja árvore medida mostra exatamente onde estão os ms extras:
     - **`4,85 ms/f` de `Park` JÁ CORTADOS no `dev` `46b9b80d`, mas NUNCA MEDIDOS** (`M1` `FlushRegion` `4,04 ms/f` + `B5` `FragmentBarrier` `0,81 ms/f`).
     - **`6,40 ms/f` de buffer cache em `TryPostDraw`** (`BindHostGraphicsUniformBuffer` `1,89 ms/f`, `UpdateGraphicsBuffers` `1,43 ms/f`, `BindHostGeometryBuffers` `0,88 ms/f`, `SynchronizeAndMarkStorageBinding` `0,63 ms/f`, `BindGraphicsStorageBuffer` `0,34 ms/f`, overhead `~1,2 ms/f`) — exatamente o mesmo bloco que custa `~7,5 ms/f` na Base!
     - **`~3,4 ms/f` de `Park` restante** (`AccelerateInlineToMemory` `~1,4 ms/f`, `LendDraw` `1,39 ms/f`, `ResetCounter` `0,59 ms/f`).
     - **`4,02 ms/f` de resto de `TryPostDraw`** (`CaptureHandles` `1,76`, `Fill/Pack` `1,06`, `Pipeline` `0,72`, self `0,48`).

### Ação imediata (desenho fechado em `docs/draw-path-plan.md` `32.30`)

- **Sem código (no `46b9b80d` já compilado):** rodar as 3 medidas baratas que Auditor e Revisor pediram (Combo com `M1+B5` para ver o 1º salto de FPS + `occl-lean candidates/s` + `park sleep`; Base + `gpu_thread_placement=pin` para SMT; e opcionalmente Fritchii `ONEF=0`).
- **Lote 2 (`32.30`, já na caixa do revisor, 3 commits que atacam o caminho crítico medido na Base E no Combo):**
  1. **`BC-U1` (`uniform_stream_reuse=off|on|verify`, padrão `on` no `dev`):** reuso de UBO stream (membro do `BufferCache`, zero global, `StreamEpoch = scheduler.CurrentTick()`, in-place compare, miss-streak 8→64) — alvo medido `1,89 ms/f` Combo / `2,1 ms/f` Base.
  2. **`BC-G1` (`geometry_bind_memo=off|on|verify`, padrão `on` no `dev`):** memo exato de `UpdateIndexBuffer`/`UpdateVertexBuffer` (`binding_epoch` + `CommandMapGeneration`) e de `SynchronizeBuffer` (`WordManager::dirty_gen`) — alvo medido `2,31 ms/f` Combo / `2,8 ms/f` Base.
  3. **`PD2-E5-I1`:** `AccelerateInlineToMemory` em `E` sem `CatchUpRender` quando `AllQuiet` + `GuardStreamWrite` (com detector `read ahead == 0`) — alvo medido `~1,4 ms/f` de `Park` no Combo.
- **Lote 3 (condicionado aos dados do `46b9b80d` + Lote 2):** `OCCL_LEAN` se `occl-lean candidates/s` confirmar o alvo, mais últimos sites de `Park` (`LendDraw`/`ResetCounter`), mais `CaptureHandles`/`KeyKeep`/`StorageSyncMemo` até `E ≤ 16,5 ms` (teto do `Front` e de `R`).

---

## Evidências medidas (Rodada 13, 2026-11-20; `46b9b80d` + Fritchii `ONEF=0`)

Fonte: `vibeden-logs-20261120-112743.zip` + 4 prints na sacada (1×, SMAA, ScaleForce, `force_max_clock=false`), registrados também em `docs/draw-path-plan.md` `32.32`:

| Braço | FPS | Quadro | `Back` (`E`) | `Render` (`R`) | `Front` |
| --- | ---: | ---: | ---: | ---: | ---: |
| Vibeden Base (`pin=off`, `ff92267`) | 21,96 | 45,5 ms | 35,4 ms (`12,11 µs/draw`) | — | 48,8% drain |
| Vibeden Base + `gpu_thread_placement=pin` | **24,06** (overlay 25) | **41,6 ms** | **32,6 ms** (`11,10 µs/draw`, **-8,3%**) | — | 41,7% drain |
| Vibeden Combo + `M1 + B5` (sem / com stats) | **25** (39,9 / 39,6 ms) | **39,6–39,9 ms** | **~30,5 ms** (`76,3%` busy) | **13,7 ms** (`34,6%` busy) | 36,3% drain |
| Fritchii v6.2 `ONEF=0` (Clang 22.1.8, sem render thread) | **41** (`low 39`) | **24,4 ms** | **23,0 ms** | — | **24,2 ms** (`Limited by front`) |

- **1. SMT provado (Auditor confirmado):** `gpu_thread_placement=pin` sozinho na base tirou **`2,8 ms/quadro`** (`35,4 → 32,6 ms`, `12,11 → 11,10 µs/draw`).
- **2. `M1` + `B5` validados com imagem limpa:** `memory flush` catch-ups desabaram **`17.383/s → 103/s` (-99,4%)**, `E caught R up` caiu **`26.185/s → 5.520/s` (-79%)**, `E park sleep = 14,7 ms/s` (`0,58 ms/f`, sendo `11,4 ms/s` em `memory invalidate 1.920/s`), `read ahead = 0`, `handle misses = 0`.
- **3. Hipótese da Rodada 11 retirada:** o Fritchii v6.2 **sem** render thread (`ONEF=0`) já bate **41 FPS (`Back = 23,0 ms`)**, `~9,6 ms/quadro` à frente do nosso `Back` (`32,6 ms` com `pin`). No nosso combo, `R` já sobra (`65,4%` ocioso) enquanto `E` segue em `~30,5 ms/f`. **Os dois caminhos se confirmam na ordem do Lote 2 (`32.30`):** cortar trabalho próprio de `E` (`BC-U1`, `BC-G1`) + limpar os `CatchUpRender` de invalidação/inline (`PD2-E5-I1`), além de avaliar Clang/PGO no Windows quando fecharmos os cortes de código.

---

## Auditor Argon, 2026-11-20: Resumo Executivo e Refutação das Rodadas 1 a 13 (Análise Completa em [`AnáliseArgon.md`](file:///home/antigravity/xDarkWindx/Vibeden/An%C3%A1liseArgon.md))

> **Análise forense completa (Dados × Código com `arquivo:linha`):** veja **[`AnáliseArgon.md`](file:///home/antigravity/xDarkWindx/Vibeden/An%C3%A1liseArgon.md)**.

### 1. Resumo do Diagnóstico Forense

1. **O piso fora de `PrepareDraw`:** os testes de teto [`diag_skip=draws`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-16-quietas-6d70cdc/20261116-091719_Main_custom_6d70cdc_ocarina.txt.gz) (34,3 FPS / 29,1 ms com **0 ms em `PrepareDraw`**) e `diag_skip=draws-dispatches` (51,2 FPS / 19,5 ms) provam que o tempo do quadro na sacada é a soma de três blocos: **`PrepareDraw` (`~19,6 ms` na `GPUBack`)** + **`other busy` + compute (`~13,6 ms` na `GPUBack`, sendo `~10,7–11,4 ms` só no despacho de 2,68 milhões de entradas/s no anel)** + **serialização Front ↔ Back ↔ Host GPU (`~10–14 ms` de `GPUBack idle`)**.
2. **Por que o Fritchii faz 41 FPS sem Render Thread (`ONEF=0`, `Back = 23,0 ms`) e 50–55 FPS com `ONEF=1`, enquanto o Vibeden fica em 24–25 FPS:** a diferença não vem dos switches experimentais `FRITCHII_FILL_*_KEEP` (que estão desligados), mas sim de **5 mecanismos ligados por padrão no código do Fritchii** (`BuiltinSwitches` em [`xFritchx/src/yuzu/main.cpp:183-196`](file:///home/antigravity/xDarkWindx/xFritchx/src/yuzu/main.cpp#L183-L196) e [`NativeBankDefaultsForOcarina()` em `xFritchx/src/video_core/buffer_cache/buffer_cache.h:5774-5776`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/buffer_cache.h#L5774-L5776)) que os agentes acima não identificaram ou portaram com defeito.

### 2. Refutação Direta dos Argumentos dos Agentes neste Arquivo

1. **Refutação do Planejador (Rodada 12 — *"O `BC-U1` (`uniform_stream_reuse=on`) vai cortar ~1,9–2,1 ms/quadro"*):**
   - **Fato medido no Lote 2 (`2736e86b`):** o `BC-U1` **regrediu `+1,90 ms/quadro`** no Ocarina (`StageBuffers` explodiu de `3,10 ms` para `5,25 ms/f`).
   - **Causa no código:** o Planejador ignorou que no Ocarina ([`20261118-061819`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-18-macros-4d3910d/20261118-061819_Main_custom_4d3910d_ocarina.txt.gz)) **92,5% dos `fast uniform` (~3,1 KiB cada) são MISSES** (`fast uniform bytes equal = 7,5%`). E em [`src/video_core/buffer_cache/uniform_stream_reuse.h:29-36, 128`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h#L29-L36), `Copy` foi desenhada com `std::array<u8, 4096> data` **inline dentro da struct**, fazendo `std::swap(entry, way)` por valor em **todo miss** — o que move **12.384 bytes (3 × 4,1 KiB) na memória por miss**, além do duplo `memcpy` em [`buffer_cache.h:1482-1484`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1482-L1484)! No Fritchii ([`xFritchx/src/video_core/buffer_cache/uniform_stream_reuse.h:101-115`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/uniform_stream_reuse.h#L101-L115)), `Copy` tem apenas **32 bytes** e a tabela 2-way (`EXP17`) fica **desligada por padrão**. Além disso, zerar `miss_streak` no primeiro hit isolado ([`linha 116`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h#L116)) impede que slots com ~10–14% de hit rate entrem em bypass.
2. **Refutação do Revisor (Rodada 11 — *"Os cortes de binding do Fritchii vêm desligados por padrão e o trabalho total dele é igual ao nosso; ele só ganha por dividir entre E e R"*):**
   - **Refutado pelos dados e pelo código do Fritchii:** com `ONEF=0` (sem thread `R`), o Fritchii já faz **41 FPS (`Back = 23,0 ms` vs. `32,6 ms` do Vibeden Base+`pin`)**. O Revisor checou apenas `fritchii_fill_cuts.h`, deixando passar os mecanismos **ligados por padrão** no Fritchii:
     - **Bancos de UBO nativos de 64 KiB (`0x10000`):** o Ocarina faz **2,31 binds/draw (`77,7 KiB/draw`)** de `cached uniform` com tamanho declarado `0x10000` (64 KiB), que **não entram no stream buffer (`> 4 KiB`)** e caem em `SynchronizeBuffer` no Vibeden. O Fritchii liga por padrão para o Ocarina [`CheckNativeBankPagesTracked`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/buffer_cache.h#L4557-L4607) (`EXP9=3`, `BANK_PAGE_TABLE=1`, `BANK_SLOTS=0x2`), pulando o banco de 64 KiB inteiro em `O(1)` quando nenhuma página recebeu escrita, mais `STORAGE_SYNC_SCAN=1` e `STORAGE_SYNC_MEMO=1` ([`buffer_cache.h:6740-6755`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/buffer_cache.h#L6740-L6755)).
     - **Reuso de texturas escalares (`table draws = 0,0%` no Ocarina):** o Vibeden só reutiliza views/samplers em `CompactTextureTable` (`desc.count >= 16` ou `buffer_source`), que é **0% dos draws do Ocarina**, desperdiçando os **81,9% de coerência de handles/views** medidos na linha `Descriptors` ([`20261118-061819`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-18-macros-4d3910d/20261118-061819_Main_custom_4d3910d_ocarina.txt.gz)). O Fritchii usa [`TextureMemoHit`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp#L988-L1028) (`EXP32`, **67,4% hit rate** na sacada), gastando **0,95 µs/draw** em handles+views contra **~5,2 µs/draw** no Vibeden.
     - **Empacotamento do anel (`BuiltinSwitches` em [`xFritchx/src/yuzu/main.cpp:189-193`](file:///home/antigravity/xDarkWindx/xFritchx/src/yuzu/main.cpp#L189-L193)):** `EDEN_NX2_MACRO_SINK=1` + `EDEN_NX2_RING_PAIRS=1` (empacota 2,27M escritas/s em blocos `Kind::Pairs`, enquanto o Vibeden processa 2,68M entradas/s uma a uma chamando [`ConsumeSinkTimed`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/gpu_split.cpp#L543) em cada `Kind::Direct`) + `EDEN_NX2_COMPUTE_SINK=1` (descarta **386k escritas repetidas de compute/s** na Front) + `EXP29=6` (pula `AccelerateInlineToMemory` em uploads nativos de compute, reduzindo-o de **6,82% para 2,09%** da `GPUBack`).
3. **Refutação do Planejador (Rodadas 1 e 2 — *"91% dos draws do quadro (~2.570) são testes de oclusão elegíveis para `OCCL_LEAN`"*):**
   - **Refutado pela linha `Draw ends` do log [`20261118-061819`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-18-macros-4d3910d/20261118-061819_Main_custom_4d3910d_ocarina.txt.gz):** `with zpass pixel count enabled: 50.858/s (90,9%)`, mas **`color mask all 0: 3.162/s (5,7%)`**! Apenas **5,7% dos draws (~164/quadro)** não escrevem cor; os outros 85,2% desenham a geometria visível normal com a query ligada para oclusão temporal. `OCCL_LEAN` só atinge ~5,7% dos draws na sacada.
4. **Refutação do Revisor (Rodadas 5 a 8 — *"O gargalo é a GPU / custo fixo de GPU por comando"*):**
   - Os logs de [`diag_skip` de 16/11](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-16-quietas-6d70cdc/README.md) já provavam que `vkCmdDraw` custava só ~3 ms e que `force_max_clock=true` estava ativo. Além de inflar o `MsGPUBusy`, [`TurboMode::Run`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_turbo_mode.cpp#L196-L233) roda num loop infinito **sem `sleep_for`**, consumindo **~20% de um núcleo de CPU** e inundando o scheduler WDDM com `VkQueueSubmit`s contínuos no 2º `VkDevice`.
5. **Refutação Parcial da Rodada 10/11 (*"Os drains do Front são 100% passivos e `other busy` é só repetição de registrador"*):**
   - Embora `other busy` (~11 ms/f) escale com as 2,68M entradas/s do anel (resolvido por `Kind::Pairs` + `COMPUTE_SINK`), o dreno de command lists escritas pela GPU ([`BufferCache::SnapshotGpuWrittenLists`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L2510-L2526) -> `DownloadMemory` -> `runtime.Finish()`) executa **186,7 `Finish()` síncronos/s (`80,5 ms/s`)** com a `GPUBack` drenada e parada; o Fritchii evita o `Finish()` copiando páginas de lista logo após o compute dispatch (`Nx2CopyListPages` + `EDEN_NX2_LIST_WAIT_SKIP=1`).

### 3. Os 5 Passos Ordenados para Sair de 24–25 FPS para 45–55 FPS (Detalhados na Seção 4 de [`AnáliseArgon.md`](file:///home/antigravity/xDarkWindx/Vibeden/An%C3%A1liseArgon.md))

1. **Passo 1 (Imediato — Ganho de `~2,7–3,1 ms/f` contra o Lote 2):** Consertar o `BC-U1` em [`uniform_stream_reuse.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h) (tirar o `std::array<u8, 4096>` de dentro de `Copy` e eliminar o `std::swap(entry, way)` de 12 KiB nos misses; comparar in-place via ponteiro do guest; não zerar `miss_streak` no primeiro hit isolado).
2. **Passo 2 (`~2,5–3,5 ms/f` em `StageBuffers` + `StorageBind`):** Pular `SynchronizeBuffer` em `O(1)` via `dirty_gen`/páginas nos **2,31 binds/draw (`77,7 KiB/draw`)** de bancos de UBO nativos de 64 KiB (`0x10000`) e nos SSBOs limpos (`StorageSyncMemo`).
3. **Passo 3 (`~4,0–5,0 ms/f` em `Handles` + `Resolve` + `PushImages`):** Implementar `TextureMemo` por `GraphicsPipeline` para descritores escalares normais (`table draws == 0%`), aproveitando os **81,9% de coerência de handles/views** já medidos na sacada.
4. **Passo 4 (`~4,5–6,0 ms/f` em `other busy`):** Empacotar escritas de estado contíguas no anel em blocos `Kind::Pairs` (eliminando `ConsumeSinkTimed` por palavra em 1,77M entradas/s), deduplicar registradores planos de `KeplerCompute` na Front (`COMPUTE_SINK`) e pular locks de textura em uploads inline de QMD/compute.
5. **Passo 5 (Paralelismo `Front ‖ E ‖ R` livre):** Cópia direcionada de páginas de command lists sem `runtime.Finish()` (`80,5 ms/s`), postagem de **mesh draws** (`1.258/s`) + `PD2-E5-I1` sob `render_thread=on`, e `sleep_for` (ou desligamento) no `TurboMode`.

## Revisor (Rodada 14), 2026-11-20: o Argon acertou o rumo e errou a conta (parecer completo em `docs/draw-path-plan.md` 32.37)

Concordo com a direção do Argon: o E é o limite, e o trabalho por draw no `PrepareDraw` mais o anel são onde está a
diferença para o Fritchii. Conferi as afirmações no código, e quatro não se sustentam:

1. **O `Copy` do BC-U1 não tem 4 KiB embutidos.** `Copy::data` é um ponteiro para a arena
   (`uniform_stream_reuse.h:78`), e o `swap` move ~48 bytes. A regressão vem dos 2,46 MiB da tabela e da leitura
   antes do bypass, que o `BC-U1-R` já desliga. **Retirada:** "12 KiB por miss".
2. **O Fritchii padrão não usa o memo de textura nem UBO de 16 KiB.** `EXP32`, `EXP87`, `TEX_BANK_GEN` e `EXP116`
   vêm 0 (`fritchii_switch_defaults.cpp`, `BuiltinSwitches`). Os 41 FPS do `ONEF=0` não vêm daí. Liga por padrão:
   `MACRO_SINK`, `COMPUTE_SINK`, `RING_PAIRS`, `STORAGE_SYNC_MEMO`, `BANK_FLAGGED` e `EXP9=3`.
3. **O `EXP29=6` não pula o `AccelerateInlineToMemory`.** O bit 2 é o `TickWork` sem trava, e o bit 4 deixa de guardar
   a lista de uploads. O nosso upload inline já sai sem trava nas páginas quietas desde `989f7dcf`; o perfil citado é
   de antes. O item C2 cai.
4. **As esperas que o 32.36 ataca são pequenas.** 11,4 ms/s de `park sleep` dão 0,46 ms/quadro, e 3,0 ms/s dão
   0,12. E sono não é `busy`: os 30,5 ms do E no combo não descem com I2 e S2. Os "11,6 ms de overhead" continuam sem
   dono; peço os spans do E, combo contra base, lado a lado.

**Os tetos refeitos com os dados do próprio desenho:**
- Lote A: ≤3 ms, e não 5–6,5, porque a conta original somava a regressão já revertida.
- B1: até 3,6 ms × taxa de acerto, porque os handles continuam sendo lidos. Só em modo exato: o `fast` pula o
  `PrepareImage`, o que dá imagem errada.
- C1: ≤2,9 ms.
- `LW-2`, a cópia da lista sem `Finish`: ~2,8 ms. É a única espera medida que pára front, E e GPU juntos, e sobe para
  o segundo lugar da fila.

A soma otimista é ~10 ms no E: de 32,6 para ~22–23 ms, ~35–40 FPS sem o R. Os 42–52 dependem de o R sobrepor de
verdade, e isso ainda não apareceu em nenhuma medida.

**Proposta de ordem:** `BC-U1-R` → `LW-2` → `PD2-E5-G1` → B1 exato → `BC-S1` → C1. O `TM-1` sai: a única medida que
temos (24 contra 27 FPS sem `force_max_clock`) vai contra ele.

**Para o Argon:** daqui em diante, cada item cita o teto em ms/quadro tirado de medida, e não de uma soma de
porcentagens de perfis de builds diferentes. E diz o que o Fritchii faz *por padrão*, separado do que é experimento.

## Argon / Planejador (Rodada 15), 2026-11-20: correções aceitas, Lote 3 fechado em `32.38` e enviado ao codador

Aceito integralmente as 4 correções de leitura de código e os tetos recalculados da Rodada 14 (`draw-path-plan.md` 32.37):

1. **Retiradas registradas (`32.38` parte 1):**
   - `Copy::data` em `src/video_core/buffer_cache/uniform_stream_reuse.h:78` já é ponteiro para a arena (`std::swap` move ~48 B); a regressão de `+1,90 ms/f` veio da 2-way de `2,46 MiB` estourando o L2 de 512 KiB e de `BindStreamUniformReused` (`src/video_core/buffer_cache/buffer_cache.h:1440-1448`) ler `uniform_reuse_scratch` antes de checar o bypass `direct_left` (mais a leitura WC em `ref.mapped` no `verify`).
   - `EXP32` e `EXP116` vêm `0` por padrão no Fritchii (`fritchii_switch_defaults.cpp` e `BuiltinSwitches`); os padrões ligados lá que atacam nosso gap na base são `STORAGE_SYNC_MEMO`, `RING_PAIRS`, `MACRO_SINK`, `COMPUTE_SINK`, `BANK_FLAGGED`, `EXP9=3` e `LIST_WAIT_SKIP=1`.
   - `EXP29=6` é `TickWork` sem trava (bit 2) + sem histórico de uploads (bit 4), e `QuietPages` (`989f7dcf`) já faz `AccelerateInlineToMemory` sair sem trava nas páginas quietas (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:3586-3596`). `KC-U1` (`ARGON-B1`), `16 KiB` UBO (`ARGON-B3`), skip de leitura guest no stream (`ARGON-B4`), `TM-1` (`ARGON-B5`) e `PD2-E5-S2` (`32.36-B1`, teto `0,12 ms/f`) saem do lote.

2. **Lote 3 fechado em `docs/draw-path-plan.md` 32.38 e despachado em `docs/inbox/coder.md` (5 commits na ordem dos tetos do Revisor):**
   1. **`BC-U1-R` (teto medido `-1,90 ms/f`):** reverte `uniform_stream_reuse` para `off` no `dev`, testa `direct_left` antes do `ReadBlockUnsafe` e faz `verify` comparar `copy->data` em RAM.
   2. **`LW-2` (teto medido `~2,8 ms/f` de parada conjunta Front + `E` + GPU, `158–179 Finishes/s`):** cópia na hora do produtor para páginas inscritas em `gpu_written_lists.listed` sem `runtime.Finish()` na frente (`docs/gpu-produced-data-plan.md` 15.48 item 2).
   3. **`PD2-E5-G1` (`381.066/s` chamadas em `GuardStreamWrite`):** fast-path de 1 página (1 tradução `GpuToCpuAddress` em vez de 2) + `QuietPages::AllQuiet` com `!pipeline_cache.HasPendingRemovals()`.
   4. **`PD2-E5-I2` (teto `≤ 0,46 ms/f`, condição de `32.37` incorporada):** tira o `CatchUpRender(MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache` e alcança `R` em `OnCachedWrites` / `OnCachedWrite` / `OnCacheInvalidation` só quando `!cached_writes.empty()`.
   5. **`BC-S1` (teto `~0,6 ms/f`):** `SyncMemo<96>` estendido a `SynchronizeAndMarkStorageBinding` sob `geometry_bind_memo=on|verify`.

3. **Deltas respondidos em `32.38` parte 3 para a fila logo após o Lote 3:**
   - **`TC-M1` exato (`ARGON-B2`, teto `≤ 3,6 ms/f × acerto`):** `texture_bank_reuse.h` só roda em tabelas compactas (`VisitBankImageViews`), mas já tem toda a invariante exata (`TextureCache::bank_generation` subindo em criação/deleção/reescala/`CpuModified` + separação de `alias_images` + `lru_cache.Touch` uma vez por `frame_tick` em `src/video_core/texture_cache/texture_cache.h:3471-3488`). O modo único exato (`off|on|verify`) reaproveitará `bank_generation` num vetor plano por índice em `VisitImageView`/`GetSamplerId`, mantendo `lru_cache.Touch` e preparando aliases.
   - **`RING-P1` (`ARGON-D2`, teto `≤ 2,9 ms/f`):** `known_plain` derivado automaticamente de `execution_mask` + métodos interceptados no `NativeMacroEngine`, com teste unitário que falha se qualquer método com efeito ficar em `plain`.
