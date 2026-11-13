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
