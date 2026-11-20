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
