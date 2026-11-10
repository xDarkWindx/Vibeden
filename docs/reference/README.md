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

| Subpasta | Origem | Para qual item | Como foi obtido |
| --- | --- | --- | --- |
| `lichii-nx2-d2eaae4/` | `zortos293/Lichii`, branch `nx2`, topo `d2eaae4` na leitura de 2026-11-10; GPL-3.0-or-later | alcance escrito provado do 7.9 (`gpu-contract-inventory.md` 7.9.20) | baixado por `raw.githubusercontent.com` pelo nome do branch por um agente de pesquisa; **o commit não foi fixado na URL nem o conteúdo conferido por hash** |

O que ler em `lichii-nx2-d2eaae4/` (PR #816 do Lichii, merge `ee155a55`):

- `storage_write_extent.h.txt`: o tipo `StorageWriteExtent`, `ResolveStorageWriteExtent` e `MergeStorageWriteExtent`.
- `global_memory_to_storage_buffer_pass.cpp.txt`: a classe `StoreExtentAnalysis` e o trecho que monta os descritores.
- `shader_info.h.txt`: o campo `write_extent` de `StorageBufferDescriptor`.
- `buffer_cache.h.txt` e `buffer_cache_base.h.txt`: `BindComputeStorageBuffer` (resolve a extensão com o QMD) e
  `BindHostComputeStorageBuffers` (marca a extensão, liga e sincroniza o tamanho inteiro).
