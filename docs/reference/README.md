# Biblioteca de consulta

Cópias de arquivos de outros projetos, guardadas para leitura. **Não são código deste repositório:** nada aqui é compilado,
incluído ou testado, e por isso os arquivos têm o sufixo `.txt`. Servem para um desenho citar a referência com o texto à mão,
sem depender da rede da sessão. Portar continua sendo "ler, entender e escrever do nosso jeito" (`AGENTS.md` 4), citando a
origem (repositório e commit) no commit e no arquivo.

Regras da pasta:

- Uma subpasta por origem, com o nome `<projeto>-<branch>-<commit curto>`.
- Só entra o que um item em aberto precisa ler; a linha do quadro diz qual item. Quando o item encerra, a subpasta sai.
- Arquivo copiado sem mudança, com o cabeçalho de licença original. Não editar.
- Quem copia registra de onde veio, quando, e como foi conferido.
- **Exceção: fork de referência que saiu do ar (planejador, 2026-11-13).** Quando um fork de referência (`AGENTS.md` 4) é
  apagado ou fechado, a ponta que usávamos entra aqui **inteira e comprimida** (`tree.tar.xz`), junto com os patches recentes,
  porque não dá mais para buscar. Essa subpasta não sai quando um item encerra. Continua valendo: nada dela é compilado nem
  incluído; para ler, extraia fora da árvore (`tar -xJf docs/reference/<subpasta>/tree.tar.xz -C <pasta de rascunho>`).

| Subpasta | Origem | Para qual item | Como foi obtido |
| --- | --- | --- | --- |
| `lichii-nx2-d2eaae4/` | `zortos293/Lichii`, branch `nx2`, topo `d2eaae4` na leitura de 2026-11-10; GPL-3.0-or-later | alcance escrito provado do 7.9 (`gpu-contract-inventory.md` 7.9.20) | baixado por `raw.githubusercontent.com` pelo nome do branch por um agente de pesquisa; **o commit não foi fixado na URL nem o conteúdo conferido por hash** |
| `fritchii-v5.8.4-4f5c531/` | `Frizti/Fritchii`, tag `fritchii-v5.8.4`, commit `4f5c53149b7e17d1c24445f68d79a83a3b2a17f9`; GPL-3.0-or-later. **O repositório original saiu do ar em 2026-11-13** (o `Frizti/Lichii` também) | referência permanente: tradutor nativo (`native-shader-gaps.md`), cache de buffers e texturas, lista de `perf-ledger.md` 6 | clone completo do fork `FermataRest/Fritchii` em 2026-11-13, pelo SHA do commit. **Conferido:** o SHA do commit é o mesmo da tag que esta sessão tinha clonado do original (o SHA do git cobre o conteúdo e o histórico inteiro); as 18 tags que o clone do original tinha têm o mesmo SHA no fork, e o `nx2` também (`f66ea633`) |

O que ler em `lichii-nx2-d2eaae4/` (PR #816 do Lichii, merge `ee155a55`):

- `storage_write_extent.h.txt`: o tipo `StorageWriteExtent`, `ResolveStorageWriteExtent` e `MergeStorageWriteExtent`.
- `global_memory_to_storage_buffer_pass.cpp.txt`: a classe `StoreExtentAnalysis` e o trecho que monta os descritores.
- `shader_info.h.txt`: o campo `write_extent` de `StorageBufferDescriptor`.
- `buffer_cache.h.txt` e `buffer_cache_base.h.txt`: `BindComputeStorageBuffer` (resolve a extensão com o QMD) e
  `BindHostComputeStorageBuffers` (marca a extensão, liga e sincroniza o tamanho inteiro).

O que há em `fritchii-v5.8.4-4f5c531/` (`sha256` dos três arquivos em `SHA256SUMS`):

- `tree.tar.xz` (4,6 MiB, 3.798 entradas): a árvore do commit, com `src/` (sem `src/android` e `src/dynarmic`), `docs/`,
  `tools/`, os `.md` da raiz (`NX2_NOTES.md`, `NX2_GPU_THREAD_SPLIT.md`, `AGENTS.md`, `CHANGELOG.md`), `VERSION`,
  `LICENSE.txt`, `CMakeLists.txt` e `cpmfile.json`. Não entraram: `externals/`, `dist/`, `hooks/`, `CMakeModules/`,
  `LICENSES/` (os mesmos textos de licença que este repositório já tem) e `eglantine.profdata`.
- `patches-since-2026-10-01.txt.xz` (2,1 MiB; 21 MiB aberto): `git log --since=2026-10-01 --no-merges -p --stat -M` até
  o commit, limitado a `src/video_core`, `src/shader_recompiler`, `src/common`, `src/core`, `src/audio_core`,
  `src/hid_core` e às duas notas `NX2_*.md`; 1.368 commits. É onde ler o diff de um commit que os docs citam pelo SHA
  (`zcat`/`xzcat` e procurar `^commit <sha>`).
- `commits-since-2026-09-01.txt.xz`: uma linha por commit desde 2026-09-01 (SHA, data, autor, título), 2.158 linhas.

O que **não** está guardado: o histórico anterior a 2026-10-01 como patch, os branches de PR (`pr64` a `pr66`) e o que o
autor publicou depois de 2026-11-12. Cópias de fora, enquanto existirem: os forks no GitHub (o `FermataRest/Fritchii` tem
o histórico completo, 31.055 commits) e o Software Heritage (origem `https://github.com/Frizti/Fritchii`, visita completa
de 2026-11-12). Um fork com o nome Fritchii não é automaticamente igual ao original: confira pelo SHA
(`git ls-remote <fork> | grep 4f5c5314`); o `ZuanCrisp/Fritchii`, por exemplo, tem as tags em outros SHAs.

**Cópias do usuário (2026-11-13), que passam a ser a fonte viva dos dois forks:**

| Repositório | O que é | Conferência (2026-11-13, por SHA e por diff) |
| --- | --- | --- |
| `xDarkWindx/xFritchx`, branch `main`, `85c513f2` (autor `giangero1`, 2026-11-12), guardado também no branch `giangero1-v5.8.4`. **Branch `fritchii-v6`, `c36d853a` (Frizti, 2026-11-18):** a tag `fritchii-v6` do `Frizti/Fritchii` (que voltou a responder em 2026-11-18; a `fritchii-v5.8.4` de lá é `4f5c5314`, o mesmo SHA), empurrada com o histórico completo; descende da `fritchii-v5.8.4`, não do `main` (sem o `DontInline` em compute nem o carry da query de samples). A tag e o `main` na v6 ficaram pendentes (o proxy recusa o push de tag; o force-push do `main` pede a permissão do usuário) | Fritchii **um passo depois** da `fritchii-v5.8.4`; sem tags, e o histórico não foi conferido (só a ponta foi lida) | contra `4f5c5314`: 5 arquivos diferentes (`README.md`, três de código, um teste). A diferença de `src/` está em `fritchii-v5.8.4-4f5c531/delta-v5.8.4-to-xfritchx-85c513f2.patch`. O commit `85c513f2` não está no histórico do fork `FermataRest/Fritchii` até a tag, então não dá para dizer por SHA que é do autor original; o conteúdo é o da tag mais essa diferença |
| `xDarkWindx/xLichx`, branch `nx2`, `87d84d51` (Zortos, 2026-11-13, `#1589`) | cópia do `zortos293/lichii` | o commit `87d84d51` é o segundo do `nx2` do `zortos293/lichii` na leitura de 2026-11-13 (a ponta de lá era `f1cd98c1`): mesmo SHA, mesmo conteúdo e histórico |

**Fonte primária de pesquisa: o Lichii (usuário, 2026-11-17).** Todo levantamento começa pelo `xLichx` (`nx2`), na ponta mais nova que a cópia tiver; o Fritchii só depois, e só para o que o Lichii não tem. Motivo: 43 FPS na sacada do Ocarina e 22 na praça do FE no `build-341` (`performance-roadmap.md` 1). A cópia está fora da rede de forks do `zortos293/lichii`: quem a atualiza é o usuário, com um remoto `upstream` e `git push` do `nx2` e das tags; antes de ler, confira a ponta contra a build que o usuário mediu.

Os dois precisam estar anexados à sessão para serem lidos (`add_repo`, acesso de leitura). O `Frizti/Fritchii` e o
`Frizti/Lichii` não respondem desta rede desde 2026-11-13 (o usuário confirma o `Frizti/Lichii` como desativado pelo dono).

O que a diferença do `xFritchx` traz, para quem for ler (nada portado): em `vk_query_cache.cpp`, a query de samples que passa
de 4 bancos (1.024 slots) sem reset nem report deixa de **zerar** a contagem e passa a **carregá-la** para uma query nova
(o comentário de lá diz que zerar fazia um report ler baixo demais e que as janelas de jogo do Ocarina passam de 1.024
slots): interessa a `gpu-contract-inventory.md` 7.5. Em `spirv_emit_context.cpp`, as funções de memória global passam a
`DontInline` por padrão em compute (`EDEN_NX2_COMPUTE_NOINLINE`). Em `vk_pipeline_cache.cpp`, `SetGuessMissing` nos
ambientes lidos do cache em disco.

**Máquina do usuário (`host-rtx5060ti-610.88/`).** `vulkaninfo-profile.json.xz`: o perfil que o `vulkaninfo` gera para a RTX
5060 Ti com o driver 610.88 (formato de perfil do Vulkan: `capabilities.device.properties`, `features`, `extensions`),
mandado pelo usuário em 2026-11-13. Não é código de outro projeto; fica aqui porque é material de consulta e não sai com
nenhum item. **Para quê:** o perfil e o host dos testes da nuvem (`UserProfile()` e `UserHost()` do caso oculto dos dumps)
deixam de ser suposição. O que já se lê dele (conferido no arquivo): subgrupo de 32 lanes (mínimo e máximo), com task e
mesh entre os estágios de subgrupo; `maxStorageBufferRange` 4 GiB − 1; 1.048.576 buffers de storage por estágio e por
conjunto; alinhamento mínimo de storage 16; `maxComputeSharedMemorySize` 49.152; `VK_EXT_mesh_shader` e
`VK_EXT_descriptor_buffer` presentes; controles de float independentes, preservação de zero com sinal, Inf e NaN em fp16 e
fp32, **sem** preservação nem descarte de denormal em fp32 (o que tira o M-12 de `native-shader-gaps.md` S16.16 desta
máquina). Tem identificadores do dispositivo: uso interno, como o resto da pasta.

**Segunda placa do usuário (`host-rx9070xt-2.0.416/`).** `vulkaninfo-profile.json.xz`: o mesmo perfil para a **AMD Radeon RX
9070 XT**, driver 2.0.416 (`26.10.2 (LLPC)`), mandado em 2026-11-13. O que já se lê dele (conferido no arquivo), ao lado do
da RTX 5060 Ti:

| | RTX 5060 Ti (610.88) | RX 9070 XT (2.0.416) |
| --- | --- | --- |
| subgrupo: tamanho, mínimo, máximo | 32, 32, 32 | **64, 32, 64** |
| `subgroupSizeControl`, `computeFullSubgroups` | sim | sim, sim |
| estágios em que se pode **exigir** o tamanho | todos os listados, com task e mesh | **fragmento, compute, task, mesh** (vértice, tesselação e geometria não) |
| estágios com operações de subgrupo | todos, com task e mesh | todos, com task e mesh |
| operações de subgrupo | 11 | 10 (com shuffle, shuffle relativo, voto, cédula, quad) |
| `VK_EXT_mesh_shader` | sim | sim (256 vértices, 256 primitivas) |
| `VK_KHR_cooperative_matrix` | não conferido | sim |
| alinhamento mínimo de storage | 16 | **4** |
| `maxComputeSharedMemorySize` | 49.152 | **32.768** |
| denormal em fp32 (preservar, descartar) | não, não | sim, sim; independência só em 32 bits |

**Arquivos de fatos (`host-*/host-facts.txt`, 2026-11-13, S16.33 de `native-shader-gaps.md`).** Ao lado de cada perfil, os
fatos crus que o mapeamento do emulador consome (driver, versão da API, recursos, limites, subgrupo com os estágios em que
se pode exigir o tamanho, extensões que o mapeamento testa), um `chave valor` por linha, com uma linha de cabeçalho que
diz o arquivo de origem e o `sha256` dele. Gerados por `python3 -I tools/host-profile/host_profile.py update`; o
`check` da mesma ferramenta falha quando um deles não bate com o perfil. Um fato que o perfil não tem sai como
`missing`, nunca adivinhado. O caso oculto dos dumps lê um deles com `EDEN_NATIVE_HOST_FACTS=<arquivo>` e monta o host
e o perfil como o construtor do `PipelineCache` (réplica, `native_shader_captured.cpp`).

**O que isso responde para o pedido de `hmma-design.md`:** na RX 9070 XT o subgrupo pode ser exigido em 32 lanes em
compute (mínimo 32, compute entre os estágios exigíveis, controle de tamanho presente). A etapa 1 do pedido cobre a placa.

