# Handoff: codador

Atualizado: 2026-11-12 (noite) · `dev` no commit do relato `native-shader-gaps.md` S15.55 (último código: `14902c4`) · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Entregue: pedidos 1 a 3 de `docs/inbox/coder.md` (S15.52): caso de compute na fase certa (`b6a8d57`), S15-I3 (`770f6be`), delta de S15-B6 e deixas D23, D26 a D29 do B4 (`0510abb`, `14902c4`); relato `native-shader-gaps.md` S15.55.
- Pausado a pedido do usuário. Faltam do pedido atual (acréscimos de `835d960` à caixa): Smell-D6 (`drawing_indirect` e `drawing_instances` por argumento de `PrepareDraw`), Smell-D7 (grupos de mesh pela contagem crua, sem a conversão de quads, com contador), Smell-D12 (o caso dos dumps de compute em arquivo próprio, compilável sozinho pelo `ir_suite.sh`; nada começado no código), o corte deste handoff ao teto (Rot-D4) e os itens 4 e 5 da caixa.
- Em espera desde antes: experimento O0.18.1 (braços P `aa6cfdb` e G `a61beda` no branch `tempo-o018`; relato `ocarina-plan.md` O0.18.2), à espera da rodada do usuário; não é entrega.
- Depois, em ordem: o que o planejador mandar.
- Bloqueio: nenhum.

## 2. Leia antes de agir

- A seção que o prompt citar, e só ela.
- `perf-ledger.md` 0, quando o item toca um caminho por draw, por report ou por dispatch: como se mede e como se escreve um custo.
- `handoff-template.md` 4.2: forma da entrega (relato junto das seções do item, linha do quadro, linha do `validation-log.md`).

## 3. Aguardando validação

- Computes (`c9cc7f3`): no log do Ocarina, a recusa "EmitGlobalAtomicAddF32" some; a linha de "Failed to track indirect branch" com o `unique_hash` (S15.50).
- B4 passos 5 a 8 (`a227302..b1c7b83`): build com o MSVC (`vk_*`, `vulkan_device.cpp`, `vulkan_wrapper.cpp`, `shader_cache.cpp`, `shader_environment.cpp`, `back_thread_stats.cpp`, templates do buffer cache, `tests.exe` com `native_mesh.cpp` e os `mesh_*.cpp`); Ocarina na porta e na cabana com captura contra a referência: objetos de mesh, zero recusa do estágio 3, linhas `Task and mesh shaders`, `[Mesh] ... program` e `[Mesh] pipelines`, recusas novas de S15-B5 se houver; FPS contra `180606`; FE, Bananza e Pokopia com `[Mesh]` em zero (S15.49).
- S15 B2b (`d852da7..d8612a6`): build com o MSVC (`shader_environment.cpp`); Ocarina, cabana e campo, `on` e uma partida `off`, cache de shaders fora do lugar em cada troca: luzes e sombras, recusas de compute, linhas `lowered in the barrier no-op mode`; Bananza até a caverna sem regressão (S15.24).
- D4 e D5 (`3c7a9d3`, `9e34611`): Ocarina parado na saída da cabana ~30 s, perfil `base`: as linhas `Draw ends (D4)` e `Acquire fence waits (D5)`; build com o MSVC (`back_thread_stats.cpp`, `vk_rasterizer.cpp`, templates dos caches) (`ocarina-walk-design.md` 31).
- S13.47 (`88ccf5f`, `b9867e4`): Ocarina na cabana com `EDEN_POLICY=buffer_table_depth_on_color=bind` e sem: sombras, contadores por motivo, avisos por combinação (S13.48).
- Delta de D2 (`b74334e`) e janela (`dcf8ee1`): build com o MSVC (`frame_stats_session.cpp`, `configure_debug.cpp`, `shared_translation.cpp`, o `.ui`); o campo na aba Debug; linha `ligado ... janela 4 s`; linhas `trabalho D2` com `t=A a t=B`; janelas de 4 s no log e no CSV (`ocarina-walk-design.md` 22 e 23).
- S15 B2a (`16ba3cd`): Ocarina, cena 3D: recusas `native barrier cancellation exit path` por partida, imagem (S15.10).
- S15 B1 (`814f427..4ecbce1`): Ocarina, cena 3D: a linha `lowers N swizzled adds with move lanes`, nenhuma `native swizzled add mode`, imagem contra a de hoje (S15.9).
- S15 lote A (`8b85993..1f3d433`): Ocarina, cena 3D: nenhuma linha `native shared increment mode` nem `native register shadowing mode` (S15.1).
- S13d (`4b792cb..018037b`): build com o MSVC (`vk_graphics_pipeline.cpp`, `vk_pipeline_cache.cpp`, `back_thread_stats.cpp`); a rodada de `native-shader-gaps.md` S13.43 (Ocarina na cabana, duas partidas; FE na praça); no log, nenhuma recusa `limit 1024`, as linhas `Buffer-backed texture table … element N is …` e os contadores de nulos em `Back thread tables and ranges` (S13.44).
- D2 (`4900a70`): build com o MSVC (`vk_pipeline_cache.cpp`, `vk_rasterizer.cpp`, `frame_stats_session.cpp`, o gabarito do cache); na rodada de 9.1, as linhas `[FrameStats] trabalho D2, janela #N` e a de recusas no fim da partida; custo com as estatísticas ligadas no FE (`ocarina-walk-design.md` 14).
- P-1, D1 e D3 (`356f8d6..efd0c3a`): build com o MSVC (`gpu.cpp`, `maxwell_3d.cpp`, `gpu_split.cpp`, o gabarito do cache, `shared_translation.cpp`); a rodada de `ocarina-walk-design.md` 9.1 com as três partidas do Ocarina e os outros três jogos; linhas `GPU timestamp:`, `[Policy] effective` com `native_gpu_time`, D1 e D3 (`ocarina-walk-design.md` 13.5).
- 7.11-B4 (`58d4021`): build com o MSVC (o gabarito do cache); Ocarina `Bc3` como em 7.11.15 sem mudança de imagem e de quadros; custo do staging fora do fluxo (linha `Upload path`, trás por draw, memória de staging) no Ocarina e no FE contra `c572460` (`gpu-contract-inventory.md` 7.11.15 e 7.11.16).
- 7.11 passo 1 (`4b08e36..82db15b`): build com o MSVC (`vk_texture_cache.cpp`, `vk_compute_pass.cpp`, o gabarito do cache; `shared_translation.cpp`); linha `ASTC path`; Ocarina girando em `Conservative` com `Gpu` e `Bc3` e `EDEN_BACK_THREAD_STATS=1` (transcodificações na GPU > 0, conversões na CPU 0, falhas 0, pior chamada, memória, picos de temporários, imagem); FE com `Bc3`; uma partida com `Bc1` (`gpu-contract-inventory.md` 7.11.12 e 7.11.13).
- 7.10 passo 2 e adendo (`3a7a07f..74fa5b0`, `ce36789`): build e `tests.exe` (`[discarded-ranges]`, `[clear-cover]`, `[policy-pure]`); `nvhost_gpu.cpp`, `vk_rasterizer.cpp`, `gl_rasterizer.cpp` e os templates de `texture_cache.h` e `buffer_cache.h` não compilam na nuvem; Ocarina em `Conservative` girando e voltando (memória, coletor, itens (10) e (11), zero linha `[ContainedImages]`, imagem), FE na praça, Bananza e Pokopia abrindo (`gpu-contract-inventory.md` 7.10.20).
- 7.10 passo 1 (`49c0f96..61bbd0e`): build (`vk_rasterizer.cpp`, `gl_rasterizer.cpp` e os templates de `texture_cache.h` não compilam na nuvem); item (9) da linha `View resolution (P8)` no Ocarina girando a câmera em `Conservative`, envios e `resolve` contra `d0ae8a1`, imagem; FE na praça; Bananza e Pokopia abrindo (`gpu-contract-inventory.md` 7.10.12).
- P8, correção e métricas 7 e 8 (`714ee65..2cf94dc`): build; FE na praça com as estatísticas de volta a ~19,5 FPS; itens (7) e (8) da linha `View resolution (P8)` no Ocarina girando a câmera (`history/mechanical-lot-2026-11-10.md` P8.3).
- P8 (`2a2a69a..e60bd62` (base do prompt `0603ac6`)): build; a linha `View resolution (P8)` no log do Ocarina girando a câmera e do FE, com `EDEN_BACK_THREAD_STATS=1` (`history/mechanical-lot-2026-11-10.md` P8.1).
- S13c, delta e complemento (`4c4180d..bb16eaa`): build e `tests.exe` (`[buffer-texture-index]`, `[buffer-texture-record]`); Ocarina andando ~30 s contra S13.32: linha `Single records (S13c)`, nenhuma linha `program refused: joining two vertex programs` nem `is not bound` ou `is read past the bound size`, recusas por motivo, imagem, FPS (`native-shader-gaps.md` S13.34 e S13.36).
- 7.5-D2 passo 3 (`4c4180d..814d815`): build (a máscara em push constants e o redutor novo); Ocarina andando (reports por pacote, selos, `PrepareCounter`, quadro, imagem) e FE na praça contra a âncora (`gpu-contract-inventory.md` 7.5.49).
- 7.5-D2 passo 2 (`2261a3f..3af9926` e correções `85b827e..d789fb1`): build (`renderer_vulkan/query_value_copy.h` entrou no CMake); Ocarina andando em três braços (antes, só o passo 1, os dois), com o contador de pacotes por região que cruza; `EDEN_QUERY_SEGMENT_VALUES=1` no Ocarina e no FE; FE na praça contra a âncora; imagem sem objeto sumindo ou piscando (`gpu-contract-inventory.md` 7.5.34 e 7.5.38).
- 7.5-D2 passo 1 (`7a2499b..f976522`): build; Ocarina andando (drenos por segundo, `PrepareCounter`, FPS) e FE na praça contra a âncora (`gpu-contract-inventory.md` 7.5.33).
- Alcance escrito provado (`4727400..559a45b`): build; linhas `[NativeStorage] no proven write extent` e contadores; A/B sem
  chave contra `EDEN_NATIVE_SSBO_MARK_EXTENT=0` no FE; Ocarina (`gpu-contract-inventory.md` 7.9.31).
- S13b (`33d4fc5..abe8179`): build; linha `[BufferTexture] ... null descriptor`; Ocarina andando e FE (`native-shader-gaps.md` S13.16).
- 7.9.9-E1 (`26b96e3..4963cde`): build, `tests.exe` e o A/B de `gpu-contract-inventory.md` 7.9.11; o lote Windows está em
  `handoff-planner.md` 3.

## 4. Passagens em aberto

- Para o revisor: deltas de S15-B7 (`b6a8d57`), S15-B6 com as deixas do B4 (`0510abb`, `14902c4`) e S15-I3 (`770f6be`), relato `native-shader-gaps.md` S15.55 · espera: parecer só desses pontos (conferir a regra da memória de saída e a suposição dos built-ins; a ordem nova da leitura do tamanho com aliasing).
- Para o revisor: computes recusados, `ab07f18..c9cc7f3`, relato `native-shader-gaps.md` S15.50 · espera: revisão do diff (conferir o laço de compare-exchange do `AddF32`, o retorno zero sem buffer e o caso estendido).
- Para o planejador: achado 3 de S15.50 (dois computes abortam em `DefineGlobalMemoryFunctions`) e o hash que falta para o segundo compute · espera: decisão.
- Para o revisor: B4 passos 5 a 8, `a227302..b1c7b83`, relato `native-shader-gaps.md` S15.49 · espera: revisão do diff contra S15.48 (conferir as dez lacunas locais do relato, em especial as recusas de S15-B5 na tradução, o zero da contagem no prólogo da task e a lista do que o draw de mesh pula).
- Para o revisor: S15 B3 commits 2 e 3, `5d77834..11b961f`, relato `native-shader-gaps.md` S15.26 · espera: revisão do diff contra S15.21 e S15.25 (lista estendida com a amostra `Dref`).
- Para o revisor: delta de Walk-B7/B8 do D5, `ddd714c..4a18c53`, relato `ocarina-walk-design.md` 35 · espera: parecer só dos dois bloqueantes.
- Para o revisor: alvos de `BRX` da captura, `5be8dd5`, relato `native-shader-gaps.md` S15.27 · espera: revisão do diff; para o planejador, se o sal sobe por causa do frontend direto.
- Para o revisor: S15 B2b, `6f12e66..d8612a6`, relato `native-shader-gaps.md` S15.24 · espera: revisão do diff contra S15.22 (conferir o retry só nas duas recusas, o pareamento no modo sem tokens, `RequireTokenRefusal` nos 9 casos e a falta do caso de S15-D9).
- Para o planejador: S15 B3 parado (`native-shader-gaps.md` S15.23) · espera: decisão sobre o braço que é resultado de amostra; achado dos alvos de `BRX` da captura confirmado (S15.23).
- Para o revisor: D4 e D5, `fbc8be5..9e34611`, relato `ocarina-walk-design.md` 31 · espera: revisão do diff contra a seção 30 (conferir `ProcessDraw` com a mesma ordem de checagens, o contador de fences em voo só com as estatísticas, e a leitura do estado das fences pela frente depois do dreno).
- Para o revisor: rascunho do S15 B2b, `native-shader-gaps.md` S15.16 (protótipo `e135888`, `tempo-s15b2b`) · espera: revisão do desenho (conferir a leitura do `AddLabel`, o comparador `cfg_cmp` e as perguntas em aberto de S15.16 4).
- Para o revisor: S13.47, `88ccf5f`, `b9867e4`, relato `native-shader-gaps.md` S13.48 · espera: revisão do diff (conferir a escolha nova só para cor com a política, o aviso por combinação e a nota de mitigação).
- Para o revisor: deltas de Walk-B5 (`56da84c`) e Walk-B6 (`3012c31`), relato `ocarina-walk-design.md` 27 · espera: parecer só dos dois bloqueantes.
- Para o revisor: S15 B2a, `5cb1b61..16ba3cd`, relato `native-shader-gaps.md` S15.10 · espera: revisão do diff contra S15.5 e S15.8 (conferir as quatro máscaras contra `ampere_isa_table.h` e a checagem de tamanho antes de cada leitura).
- Para o revisor: S15 B1, `814f427..4ecbce1`, relato `native-shader-gaps.md` S15.9 · espera: revisão do diff contra S15.7 (conferir a negação sob o mesmo predicado, o oráculo do commit 1 e o fold de gradiente, que não alcança o `0xd7`).
- Para o revisor: S15 lote A, `8b85993..1f3d433`, relato `native-shader-gaps.md` S15.1 · espera: revisão do diff (conferir o offset do `ATOMS` no campo do Maxwell e a recusa com `stride`; os campos do `AST` na tabela de pressão).
- Para o revisor: S13d, `4b792cb..018037b`, relato `native-shader-gaps.md` S13.44 · espera: revisão do diff contra S13.43 (conferir a preparação separada da classificação, o par `(0, 0)` e o lookup do TIC 0 que ele traz, ponto 1 do relato; a contagem de 1.025 e o limite de reserva de 1.024).
- Para o revisor: P-1, D1 e D3, `356f8d6..efd0c3a`, relato `ocarina-walk-design.md` 13 · espera: revisão do diff contra 9.1 a 9.3 (conferir a regra de sessão e a política no `GPU::Impl`; a contagem do D1 depois de `AddImageAlias`; a origem do D3 pelo bit `Direct` e por `CallMacroMethod`).
- Para o revisor: delta de 7.11-B4, `58d4021`, relato `gpu-contract-inventory.md` 7.11.16 · espera: parecer só de B4 (conferir o escopo da guarda em `RefreshContents` e a exclusão do OpenGL).
- Para o revisor (revisão agrupada do lote): P8, `714ee65..2cf94dc`, relato `history/mechanical-lot-2026-11-10.md` P8.3 (conferir: nenhum ponto do P8 lê memória mapeada; o caminho da deleção ajustado antes de cada `DeleteImage`).
- Para o revisor (revisão agrupada do lote): P8, `2a2a69a..e60bd62` (base do prompt `0603ac6`), relato `history/mechanical-lot-2026-11-10.md` P8.1 (conferir: a métrica 3 é trabalho e não duração; o desvio por view visitada com as estatísticas desligadas).
- Para o revisor: `8c7ac8b` e `521e618` (Tools-B1/B2, relato `history/tools-review-2026-11-11.md` Tools.2) · espera: parecer só de B1 e B2.
- Para o revisor: 7.5-D2 passo 3, `4c4180d..814d815`, relato `gpu-contract-inventory.md` 7.5.49 · espera: revisão do diff contra 7.5.47 (conferir: `Totals::Complete` e a regra de span contíguo, `ResetTail` nos quatro casos, a máscara só no `Packet` e capturada por valor, a linha `Sample segments`; o que o MSVC ainda não compilou).
- Para o revisor: S13c-B5, relato `native-shader-gaps.md` S13.36 e linha do `validation-log.md` para `14991c4..bb16eaa` · espera: parecer só desse ponto (S13.37).
- Para o planejador: lacunas 2 e 3 de `native-shader-gaps.md` S13.36 (textura comum que deixa o número a um registro único; a raiz da tabela sem teste de tamanho) · espera: decisão.
- Para o revisor: 7.5-D2 passo 2, correções de 7.5-B7 a B10, `85b827e..d789fb1`, relato `gpu-contract-inventory.md` 7.5.38 · espera: revisão do delta contra 7.5.37, 7.5.40 e 7.5.42 (conferir: o invariante "cauda com report implica lugar livre" e a lista de caminhos de selo; a barreira por cópia em `query_value_copy.h` e que o `SyncValues` real a usa; a terceira mutação de B7, só pelas já existentes; o que o adaptador não compilou na nuvem).
- Para o revisor: 7.5-D2 passo 1, `7a2499b..f976522`, relato `gpu-contract-inventory.md` 7.5.33 · espera: revisão do diff contra 7.5.29 (conferir a máscara só limpa em `Retire` e que o `gpu.cpp` do harness é o único tamanho fixo achado).
- Para o revisor: alcance escrito provado do 7.9, `4727400..559a45b`, relato `gpu-contract-inventory.md` 7.9.31 · espera: revisão do diff
  contra o desenho fechado 7.9.26.
- Para o revisor: `8c7d9af` (delta de 7.10-B7, relato em `gpu-contract-inventory.md` 7.10.26) · espera: parecer só de B7.
- Para o revisor: `7ae4902` e `616da48` (aviso do ASTC e métrica 13; `history/mechanical-lot-2026-11-10.md` P8.4) · espera: parecer no próximo lote mecânico.
- Para o revisor: `2a836bf` (o `mime` volta a ser `std::span<const u8>`; erro C2679 que só o MSVC deu) · espera: parecer no
  próximo lote mecânico.
- Para o revisor (revisão agrupada do lote): M1, `3e4ff57..be070df`, relato `history/mechanical-lot-2026-11-10.md` M1.1.
- Para o revisor (revisão agrupada do lote): M2, relato `history/mechanical-lot-2026-11-10.md` M2.1.
- Para o revisor (revisão agrupada do lote): M3, relato `history/mechanical-lot-2026-11-10.md` M3.1.
- Para o revisor (revisão agrupada do lote): M4, relato `history/mechanical-lot-2026-11-10.md` M4.1.
- Para o revisor (revisão agrupada do lote): M6, `62ce93b..90d5cbc`, relato `history/mechanical-lot-2026-11-10.md` M6.1.
- Para o revisor (revisão agrupada do lote): M5, `af2932e..6793577`, relato `history/mechanical-lot-2026-11-10.md` M5.1.
- Para o revisor: S13b, `33d4fc5..abe8179`, relato `native-shader-gaps.md` S13.16 · espera: revisão do diff contra S13.11 e S13.15 (conferir que `make_sampled` passa os valores reais).
- Para o revisor (revisão agrupada do lote): M7, `b951a00..ce99082`, relato `history/mechanical-lot-2026-11-10.md` M7.1.
- Para o revisor: 7.9-B4, `ec5e32a..30e493f`, relato `gpu-contract-inventory.md` 7.9.25 (função pura e teste; a fiação dos dois `BindHost*` segue sem teste) · complemento entregue em `314a7d3..99d241c`, relato 7.9.28 · espera: parecer do delta.

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| `CSMTEST` com destino vivo vale falso (concessão declarada, hipótese) | evidência da ISA | `native-shader-gaps.md` S12.4, S12.5 |
| `msvc-check` com saída 3 (clang falhou) não é "0 achados" | — | `tools/msvc-check/README.md` |

## 6. Aberto

nenhum (a fila é do planejador).

## 7. Retirado

nenhum.

## 8. Armadilhas desta tarefa

- `vk_*.cpp` compilam na nuvem quando os cabeçalhos `*_spv.h` existem: gere-os com o `glslangValidator` (opções do
  `host_shaders/CMakeLists.txt`) numa pasta e ponha-a no `CPATH` antes do `msvc-check`; as quatro variantes inteiras do
  MSAA vêm do mesmo `.frag` com defines.
- `git diff --check` acusa o CR de todo arquivo CRLF (`texture_cache.h`): rode-o excluindo esse arquivo.

- `storage-cache-harness` e `command-list-harness` param no `logging.h` com o fmt 9 do apt: aponte `FMT_INCLUDE` e
  `CMD_DIAG_INCLUDES="-I <dir>"` para um fmt 10 ou mais novo (os cabeçalhos que o `msvc-check` baixa servem).
- Harness: rode como `sh tools/.../run.sh` (param na primeira falha); apague o binário de uma build que falhou antes de rodar
  de novo, senão o resultado é falso.
- `mutants.sh` roda cada caso sozinho: vírgula no nome precisa de `\\,` no Catch2; no dash use `printf`, o `echo` expande `\n`.
- Mutação que não compilou não conta: refaça. Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.
- Tradutor nativo: `native_shader.cpp` inteiro no `ir_suite.sh` tem seis SIGSEGV e seis casos ocultos sem fixture,
  preexistentes (`native-shader-gaps.md` S10.5); compare caso a caso contra a base. Aceitar um programa não prova a imagem.
- Testes do Dynarmic na nuvem pedem CMake próprio, com xbyak e fmt 10 baixados à parte (`game-notes.md` C1.3).
- Log emitido antes de `Log::Initialize` se perde (o `System` é construído antes, nos dois frontends).
- `msvc-check` nos `vk_*` pede `libx11-dev` e os pacotes do ffmpeg (`AGENTS.md` 6); lambda com argumento padrão dentro de `ConfigureImpl` derruba o clang 18.
- `command-list-harness` e `storage-cache-harness` pedem fmt 10 (o apt traz o 9): rode antes o `ir_suite.sh`, que baixa os
  cabeçalhos para `/tmp/native-ir/fmtinc`, e passe `CXX="g++ -isystem /tmp/native-ir/fmtinc"` ao primeiro.
- O executor de mutações só aceita asserção: `FAIL()` e exceção num caso viram erro do executor (saída 2), não derrubada.
- Não lance dois scripts que chamam o `ir_suite.sh` ao mesmo tempo: refazem o mesmo Makefile e um deles falha no build.
  Escalone o início (~1 min) e dê a cada um a sua pasta de saída.
- Com outro codador em paralelo: `git pull --rebase origin dev` antes do push.
