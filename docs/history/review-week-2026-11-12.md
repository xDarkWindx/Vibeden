# Exame de rotina do revisor: commits da semana (2026-11-06 a 2026-11-12)

Pedido do usuário (2026-11-12): revisão geral dos commits da semana, de rotina, sem testes pesados. Árvore lida:
`8e5cd7c`. Faixa: `7810fc1^..8e5cd7c`, 1.080 commits, 329 deles em `src` ou `tools` (251 em `src`). A auditoria anterior
(`audit-2026-11-10.md`) cobriu até `c41d8ef`; a leitura de código deste exame se concentra no que entrou depois.

## 1. Resultado

**Sem [B] novo.** Os [B] abertos continuam os dos pareceres de hoje (`handoff-reviewer.md` 1). Oito deixas, todas para o
planejador decidir; nenhuma volta ao revisor.

| Achado | Rótulo | Onde agir |
| --- | --- | --- |
| Lote P8 (`e60bd62`, `87ea070`, `2cf94dc`, `616da48`, `7ae4902`) nunca tinha passado pelo revisor | `aprovado` por leitura, seção 3 | nada; estado de P8 em `perf-ledger.md` |
| `diagsession-json` com o servidor de símbolos (`234990c`, `fa976dc`) sem revisão | `aprovado` por leitura, seção 3; falta a conversão no Windows (`handoff-planner.md` 3) | nada |
| O índice do código só enxerga arquivo com o cabeçalho SPDX "Vibeden contributors"; 19 arquivos nossos criados na semana não têm cabeçalho | [D] Rot-D1 | `tools/code-index`, cabeçalhos |
| `EDEN_NATIVE_SHADER_CS` e `EDEN_NATIVE_SPIRV_OUT` (`7bf28ea`) fora de `env-switches.md` | [D] Rot-D2 | junto de S15-B7 |
| `validation-log.md` reescrito em pelo menos 12 commits para trocar SHA depois de rebase | [D] Rot-D3 | método de entrega |
| Handoffs acima do tamanho do modelo: planejador 203 linhas (teto 110), codador 132 (teto 40) | [D] Rot-D4 | os dois handoffs |
| `native-texture-handle-probe` fora da lista de ferramentas de investigação do `AGENTS.md` 6 | [D] Rot-D5 | `AGENTS.md` 6 |
| `fence_manager_deferred.cpp` e `query_publication.cpp` estão em `src/tests` e fora do `CMakeLists.txt`: só o harness os compila | [D] Rot-D6 | cabeçalho dos arquivos ou `test-suite-health.md` |
| Branches sobrando no remoto: 12 `ccr-*`, `claude/quirky-pasteur-63hbxx`, `tempo`, `tempo-o018`, `tempo-revert-79`, `tempo-s15b2b` | [D] Rot-D7 | usuário (o proxy pode recusar a agente apagar) |
| Rastro só com estatísticas na linha da imagem mais reenviada (vários atômicos lidos sem trava) | [D] Rot-D8 | P8, se a linha for usada para decidir |

**Riscos que já estavam abertos e continuam (não são achado novo):** 7.9-B6, crítico preexistente, aberto desde
2026-11-10 e sem desenho; o `main` está 814 commits atrás do `dev`; nada do que entrou depois de `0edacc7` (B4 passos
5 a 8, computes) foi compilado pelo MSVC.

## 2. Método e alcance

| Conferência | Como | Resultado |
| --- | --- | --- |
| Todo código passou pelo revisor? | script descartável: cada commit que toca `src` ou `tools` contra os SHAs e as faixas citados em seções de parecer, de auditoria e em linhas do revisor do `validation-log.md` | 6 commits de produção sem citação: os cinco do lote P8 e `06ac5a7` (só comentário). Limite do método: citação não mede profundidade |
| Caminho de código por jogo (`AGENTS.md` 4) | busca por ID de título e por comparação de `program_id` em `video_core`, `shader_recompiler` e `core` | nenhum |
| Identificador de modelo (`AGENTS.md` 3) | mensagens de commit fora das linhas de atribuição; `src` e `tools` | nenhum |
| Variáveis de ambiente | todo `getenv("EDEN_...")` de `src` contra `env-switches.md` | 24 lidas, 2 fora (Rot-D2); as três leituras novas desde `c41d8ef` são feitas uma vez, em construtor |
| Linhas acrescentadas desde `c41d8ef` (9.103 em produção) | busca por `getenv`, `TODO`/`FIXME`, `sleep_for`, `detach`, `const_cast` | nada além das três leituras acima |
| CRLF de `texture_cache.h` | contagem de linhas com e sem CR | 3.612 com, 0 sem |
| Índices | `code_index.py --check`, `logs_index.py --check`, `shader_zip.py check` | 0 problemas nos três; 5 avisos do índice de logs (um deles: Pokopia com 1 partida) |
| Harnesses listados | cada `tools/*-harness`, `*-probe` e `*-bench` em `AGENTS.md` 6 e em `tools/README.md` | 1 fora do `AGENTS.md` (Rot-D5) |
| Testes registrados | cada `.cpp` de `src/tests` no `CMakeLists.txt` | 2 fora (Rot-D6) |
| Casos `[!shouldfail]` | contagem no começo e no fim da faixa | 5 e 16 ocorrências; não conferi caso a caso |
| Mensagens e histórico | assunto em inglês, merges, autores | sem assunto em português, sem merge |

**Não rodou:** harness, mutação, sanitizer, `msvc-check`, jogo. Não reli por dentro o que a auditoria de 2026-11-10 deixou
como "não auditado" e que depois ganhou parecer por item (áudio, vídeo, políticas, tradutor de shaders).

## 3. Leituras

**Lote P8** (`texture_cache/resolve_stats.h` e a fiação em `texture_cache.h`, `back_thread_stats.*`; classe mecânica).
Verificado por leitura em `8e5cd7c`:
- com as estatísticas desligadas sobra, por upload, o construtor de `UploadTimer` (uma carga de `BackStats::Enabled()`
  e um vetor zerado), os desvios de `Mark` e uma leitura de `thread_local` em cada `ResolveStats::Scope` (entrada nova,
  criação, upload, alias); nada no caminho de acerto do cache. Custo não medido;
- com elas ligadas, todo upload não acelerado passa por `CityHash64` dos bytes do jogo; o tempo vai para a etapa
  `StageHash`, fora de `UploadTimer::Cost()`, então o relatório separa a interferência (5.9);
- `87ea070` tira a leitura do buffer de staging mapeado, e o comentário diz por quê;
- **Rot-D8:** `image_upload_top_*` são sete atômicos gravados em sequência sob o lock do cache e lidos sem ele; o
  relatório pode misturar campos de duas imagens. Alternativa: um contador de versão par/ímpar em volta da gravação.
- `7ae4902`: uma linha `LOG_WARNING` no construtor do runtime, pela combinação de três configurações.

**`diagsession-json`, servidor de símbolos** (`fetch`, `candidates`; verificado por leitura): o nome do PDB é reduzido
ao nome de arquivo e recusado se não for um; a chave vem de `uuid.UUID`; o que chega é conferido pela assinatura MSF e
gravado por arquivo temporário e `os.replace`; PDB cuja pasta de origem existe na máquina não é pedido. Sem teto de
tamanho na leitura da resposta (PDBs do sistema têm poucos MiB). A linha `symbols:` num log real continua pendente.

**Rot-D1, detalhe.** `code_index.py`, `ours`: arquivo sem a marca não entra na conferência, e erro de leitura vira "não
é nosso" sem aviso. Sem cabeçalho: `tools/diagsession-json/diagsession_json.py` e `test_diagsession_json.py`,
`tools/command-list-harness/extract.py`, `tools/storage-cache-harness/extract.py` e `fakes.h`, e 14 substitutos em
`tools/nx2-audio-harness/fakes/`. Alternativa: cabeçalho neles, e o `--check` acusa arquivo rastreado de `tools/` e de
`src/tests/` sem linha SPDX nenhuma.

**Rot-D3, detalhe.** Exemplos: `12b1b7d`, `f7a91ba`, `fb9ca51`, `2b25317`, `22fbfc7`, `ada0dbd`, `ec5e32a`, `963ccb7`,
`b5a584e`. A causa é a linha de entrega escrita antes do rebase sobre o `dev`. Alternativa: escrever a linha depois do
rebase, ou corrigir acrescentando uma linha ("corrige o SHA da linha de <data>"), nunca editando.

## Decisões do planejador sobre Rot-D1 a Rot-D8 (2026-11-12)

- **Rot-D1, feita:** os 20 arquivos nossos sem cabeçalho (os `.py` do `diagsession-json`, os `extract.py` e os `fakes`
  dos harnesses, o exemplo de configuração do Windows) ganharam o SPDX do projeto e entraram em `docs/code-index.md`. O
  `code_index.py --check` passou a acusar todo arquivo de código sem SPDX nenhum, com a lista explícita das exceções
  herdadas (dynarmic, room, `present_area.frag`, `VectorDrawable2Svg.py`), para não voltar a acontecer.
- **Rot-D2, feita:** `EDEN_NATIVE_SHADER_CS` e `EDEN_NATIVE_SPIRV_OUT` em `env-switches.md`, como variáveis só de teste.
- **Rot-D3, feita (regra):** `AGENTS.md` 2, "Histórico para voltar atrás": a linha da entrega é escrita depois do último
  rebase, ou cita "(este commit)" ou o relato; linha antiga não se edita, SHA que mudou ganha linha nova.
- **Rot-D4, feita no do planejador (203 → 109 linhas):** o lote do Windows foi para `docs/windows-pending.md` e o aberto
  sem dono para `docs/backlog.md`, sem mudar texto; o excesso das seções 7 e 8 foi para
  `history/handoff-planner-record.md`. O do codador é pedido ao codador (`inbox/coder.md`).
- **Rot-D5, feita:** `native-texture-handle-probe` na lista de ferramentas de investigação do `AGENTS.md` 6.
- **Rot-D6, feita (nota):** os dois testes fora do `CMakeLists.txt` ficam assim de propósito enquanto dependerem dos fakes
  do harness; nota em `test-suite-health.md`.
- **Rot-D7, do usuário:** os branches sobrando no remoto (12 `ccr-*`, `claude/quirky-pasteur-63hbxx`, `tempo`,
  `tempo-o018`, `tempo-revert-79`, `tempo-s15b2b`) o usuário apaga; o proxy pode recusar a agente.
- **Rot-D8, `parado`:** os sete atômicos de `image_upload_top_*` lidos sem trava podem misturar duas imagens no relatório.
  Só importa se a linha for usada para decidir; aí entra o contador de versão par/ímpar que a revisão sugere.
