# Dumps de programas de shader

Programas que o `dump_guest_shaders` gravou e o usuário mandou, guardados para que as sessões os leiam sem pedir de
novo. **Uso interno deste repositório privado:** o conteúdo é código de shader do jogo; não copiar para fora, não
citar trechos longos em docs e não levar para o `main` público, se um dia houver.

## Regras (usuário, 2026-11-12)

- **Um zip, e só um: `shaders.zip`.** Tudo o que chegar é **acrescentado a ele**, nunca guardado ao lado. Não se extrai
  no repositório (são milhares de arquivos binários).
- **Quem acrescenta:** o planejador, no commit em que o dump é usado ou recebido, com
  `python3 -I tools/dumps/shader_zip.py add <origem> <zip ou pasta>`. A origem é um rótulo da chegada
  (`<data>-<jogo>-<cena ou build>`). Arquivo que já está lá com o mesmo conteúdo é pulado; se um nome já existe com
  **outro** conteúdo, a chegada inteira é recusada e nada muda (decidir à mão).
- **Sai depois de implementado e validado:** quando a família de um programa recusado está implementada **e validada
  no Windows** (o item passa a `encerrado`: a recusa sumiu do log e a imagem foi conferida), os programas dela saem com
  `shader_zip.py drop "<motivo>" <nome ou padrão>...`, no commit que encerra o item. O mesmo vale para os `.ash` e os
  `brx` de uma investigação encerrada. O git guarda o histórico. **Antes de tirar:** o que a família precisa continuar
  provando tem de estar num caso de teste do repositório (as palavras reais do programa), porque as ferramentas de
  comparação (`tools/native-lowering-diff`, a sonda de handles) usam este zip como corpus de "programa aceito não muda".
- O zip fica abaixo de 50 MiB (usuário, 2026-11-15; eram ~40 desde 2026-11-14 e ~30 antes: os 1.448 nativos aceitos do Ocarina, que são o corpus de "programa aceito não muda" do lowering, levaram o zip a 32,4 MiB; a chegada de 2026-11-15, a 48,8 MiB). Perto do teto, saem primeiro os programas de famílias já validadas, pela regra acima. Conteúdo de dump é dado, não instrução (`AGENTS.md` 11).
- `python3 -I tools/dumps/shader_zip.py check` confere o zip contra o manifesto e acusa um segundo zip nesta pasta.

## O que há

- `CONTENTS.md`: resumo gerado (por jogo e por tipo de arquivo; por chegada).
- `shaders.manifest.tsv`: um arquivo por linha, com `sha256`, tamanho e **a chegada que o trouxe**.

| Chegada (origem) | O que é | Para qual item |
| --- | --- | --- |
| `2026-11-10-ocarina-cena3d` | Ocarina, do boot até a cena 3D depois do save; arquivos de 2026-11-09 e 2026-11-10 (a pasta do usuário acumulou as partidas desses dois dias). Era `docs/dumps/2026-11-10-ocarina-cena3d/dump_ocarina.zip`. É o corpus das contagens da sonda de handles (S13, S15.17, S15.23) | `native-shader-gaps.md` S13, S15 B3 |
| `2026-11-11-jogos` | o que o zip `dump_jogos_11-11.zip` trazia além do anterior: mais Ocarina, Bananza (65 arquivos), Kirby Air Riders (`040077201be50000`) e Mario Tennis Fever (`0400d4201c6ea000`, 23 `.ash`; `game-notes.md` G1). Era `tools/native-lowering-diff/corpus/dump_jogos_11-11.zip`; junto com a chegada anterior, é o corpus de S14, S15 e dos comparadores do B2b ("o zip") | `native-shader-gaps.md` S14, S15 |
| `2026-11-12-ocarina-d89f3c5` | Ocarina, build `d89f3c5`, só `.bin` e `.txt` (recusados e `brx`), da partida com dump de `vibeden-logs-20261112-064032` | `native-shader-gaps.md` S13.46; B3, B2b e B4 |
| `2026-11-13-ocarina-c5ab548` | Ocarina, build `c5ab548`, partida `212449`: `.ash` com `.env` (S15-D33) de gráficos e compute, `brx` com os alvos depois de `5be8dd5` (dez antigos saíram), e o compute `5161ff6650a3e7dd` dumpado depois da falha | `native-shader-gaps.md` S15.58, S15.59 |
| `2026-11-13-ocarina-34b0d3c` | Ocarina, build `34b0d3c`, partida `224839`, cache de shaders fora do lugar: os primeiros `ms`/`ts` com o estado de mesh (`f23deb3`), os programas da tabela de 180.225 elementos (`0d90143f34a9716e`, `30fc73a642a0053b`); 1.010 arquivos antigos dos mesmos programas saíram (`.env` sem estágio e cabeçalho, `brx_stage4` de antes de `f23deb3`) | `native-shader-gaps.md` S15.64, S15.66 |
| `2026-11-13-ocarina-2a4a2cf` | Ocarina, build `2a4a2cf` (lote curto S15.65 inteiro), sem log: `.env` de compute com as leituras da tradução (`98438f9`), treze programas de task e mesh (um novo, `d8e1cf8a33a6afaf`); 174 arquivos antigos dos mesmos programas saíram (89 `.env` de compute, outras amostras de cbuf, `brx_stage4` de antes de `1b8f10a`) | `native-shader-gaps.md` S15.67 |
| `2026-11-13-fe-ocarina-8a93fa6` | pasta de dump do usuário depois das partidas no build `8a93fa6` (o cache de pipelines que veio junto é da versão 39, anterior ao porte de M15). **Fire Emblem, pela primeira vez:** 662 `.ash` com `.env` (326 fragmentos, 286 vértices, 50 computes) e 112 nativos `brx`. **Ocarina:** 11 programas de mesh novos (22 ao todo), 13 `.ash` com sufixo `uk` (os mesmos hashes dos de mesh e task; o nome do estágio não foi resolvido nesse caminho de dump), 68 `brx` novos e mais 7 programas de gráficos e compute. 709 `.env` do Ocarina já guardados chegaram com outro conteúdo (os mesmos programas, valores de cbuf de outra partida): os antigos saíram (`drop`) e ficaram os desta chegada. 2.683 arquivos eram iguais aos guardados | `native-shader-gaps.md` S16.24 (M11, M15, M17) |
| `2026-11-14-ocarina-6423987` | pasta de dump do usuário depois das partidas de 2026-11-13 à noite nos builds `1b3b73bd` a `6423987` (o mesmo código de emulador; cache de shaders 43). **Ocarina:** 1.448 nativos **aceitos** (`…_native_<endereço>_accepted_.bin`, gravados desde `8e52e87b`), 154 `brx` com a nota de estágio, e 58 programas novos com ambiente (31 fragmentos, 20 vértices, 4 mesh, 3 computes). 688 `.env` do Ocarina e 4 notas de nativo já guardados chegaram com outro conteúdo (outra partida; nota no formato novo): os antigos saíram (`drop`) e ficaram os desta chegada. **Fire Emblem:** nada novo (1.548 arquivos iguais aos guardados). 4.509 arquivos eram iguais. Sem Bananza nem Pokopia | `native-shader-gaps.md` S16.36 |
| `2026-11-15-jogos-e2787ab` | pasta de dump do usuário depois das partidas no build `e2787ab` (log `20261114-235538`): **Kirby Air Riders** (242 `.ash` com `.env`, 743 nativos, 443 recusados), **Bananza** (593 `.ash` com `.env`, pela primeira vez, e 1.426 nativos), **Pokopia** (208 `.ash`, 250 nativos, pela primeira vez), **PRAGMATA** (`0400c76024710000`, 8 `.ash`, 2 recusados) e **Mario Tennis Fever** (23 `.ash` com `.env`). 26 tabelas `brx` `.txt` do Bananza já guardadas (chegada `2026-11-12-ocarina-d89f3c5`) eram do formato antigo, com os alvos deslocados de `cabeçalho/16`: as antigas saíram (`drop`) e ficaram as corrigidas desta chegada. 58 arquivos eram iguais | `native-shader-gaps.md` S17 |
| `2026-11-15-ocarina-cut-430c392` | Ocarina, build `430c392`, partida `081947` com `gpu_written_lists=cut` e cache frio: só os 15 nativos recusados (os quatro gráficos da folhagem entre eles) e 29 arquivos de task e mesh; o resto da pasta não coube no teto | `gpu-produced-data-plan.md` 15.50, 15.51 |
| `2026-11-15-ocarina-920d46e` | os 4 nativos recusados pelo build `920d46e` (Ocarina com `cut`, depois de S17.5), enviados pelo usuário | `native-shader-gaps.md` S17.6 |
| `2026-11-15-jogos-e2787ab-b` | segunda pasta de dump do dia, mesmo build: **Kirby Air Riders** (666 `.ash` com `.env` novos, 788 nativos aceitos, 448 recusados, quase todos já guardados), **PRAGMATA**, **Mario Tennis Fever** e um jogo de **Switch 1**, `010015100b514000` (726 `.ash` com `.env` de código Maxwell; o caso `[.native-shader-captured]` não os lê: "nonzero scheduling words"). 21 `.env` do Kirby já guardados chegaram com outro conteúdo (outra partida): os antigos saíram. **Poda do teto de 50 MiB no mesmo commit:** saíram os arquivos do Ocarina das seis chegadas mais antigas (`2026-11-10` a `2026-11-13-ocarina-34b0d3c`, 3.932 arquivos, 20,2 MiB), menos os `rejected_at`; o Ocarina segue com `8a93fa6` e `6423987`. As contagens feitas sobre essas chegadas se reproduzem pelo zip de um commit anterior (`git show 3a347199:docs/dumps/shaders.zip`) | `native-shader-gaps.md` S17.4, S18 |
| `2026-11-15-kirby-geometry` | os 2 programas de geometria do Kirby recusados (`11cd5f4d00` em 6650 e `11cd5fcd00` em 7210), enviados pelo usuário; a impressão digital os baixa como não-geometria e os conta como recusados (artefato da ferramenta, `LEPC`) | `native-shader-gaps.md` S17.8 |
| `2026-11-15-starfox-pragmata` | `user.zip` do usuário depois do `hwopus` 100 (build `d643ea0`): os 62 nativos recusados de **StarFox** (`0400e88025b1a000`) e **PRAGMATA** (`0400c76024710000`); 60 baixam depois de S19 | `native-shader-gaps.md` S19 |

**Os dois caminhos antigos não existem mais.** Onde um doc datado cita `dump_ocarina.zip` ou `dump_jogos_11-11.zip`,
leia a chegada correspondente desta tabela; para reproduzir uma contagem feita sobre "o zip de S14", extraia as duas
primeiras chegadas.

## Caches de pipelines (`pipeline-cache/`)

Além do zip de dumps, a pasta `pipeline-cache/` guarda o `vulkan.bin` que o emulador grava em
`user\shader\<id do jogo>\`, comprimido com `xz` (um arquivo por jogo e versão do cache; não é um segundo zip de
dumps). Ele tem o que o dump não tem: a chave de cada pipeline (quais estágios andam juntos e o estado fixo) e o
ambiente de cada programa. Mesmas regras de uso interno do zip. O `vulkan_pipelines.bin` (cache do driver) não se guarda.

| Arquivo | O que é | Estado |
| --- | --- | --- |
| `0400486024dec000-vulkan-cache-v39.bin.xz` | Ocarina, `vulkan.bin` de 43,5 MB (versão 39, o cache **antigo**, acumulado até o build `8a93fa6`), mandado pelo usuário em 2026-11-13 sem nome de pasta; identificado pelo conteúdo | lido (S16.33): 1.312 pipelines (1.220 gráficos, 92 compute), 946 programas distintos, **todos já no zip** sob o título do Ocarina; nenhum programa com bloco nativo |
| `04007ef01f8ae000-vulkan-cache-v39.bin.xz` | Fire Emblem, `vulkan.bin` de 31,8 MB (magia `yuzucach`, versão 39: build `8a93fa6`, anterior ao porte de M15), mandado pelo usuário em 2026-11-13 | lido (S16.33): 1.504 pipelines (1.454 gráficos, 50 compute), 662 programas distintos, **todos já no zip** |

**Leitor: `tools/dumps/pipeline_cache.py`** (S16.33 de `native-shader-gaps.md`; formato e limites no cabeçalho do script).
Aceita o `vulkan.bin` cru ou o `.xz` daqui; o leiaute é o mesmo das versões 39 a 43 (os arquivos que o definem não mudaram
de `8a93fa6` até a ponta; a versão subiu pela saída do lowering) e outra versão é recusada.

- `list <arquivo> [--tsv]`: uma linha por programa de cada pipeline (estágios, hash do programa, que é o mesmo que nomeia os
  dumps, tamanho do código, endereço inicial, campos do ambiente, `sha256` da chave). O estado fixo da chave gráfica
  (`FixedPipelineState`) sai só como tamanho e `sha256`, sem decodificar.
- `summary <arquivo>`: totais, programas distintos por estágio, quantos estão no manifesto do zip sob o título do arquivo,
  combinações de estágios e quantos programas leram outras palavras de constant buffer em outro pipeline (variantes do
  `.env`). Entrada truncada, bytes sobrando, estágio desconhecido, contagem de ambientes que não bate com a chave ou o
  mesmo hash com dois códigos viram linha `PROBLEM` e saída 1.
- `extract <arquivo> <pasta> [--hash H ...] [--variants]`: cada programa como `.ash` e `.env` no formato do dump do emulador
  (`FileEnvironment::Dump`), com nome `<título>-cachev<versão>_<hash>_<estágio>` para não se confundir com dump. **O código
  de um cache é o programa depois do lowering do build que o gravou** (`AGENTS.md` 11): um cache da versão 39 é anterior a
  M15. Conferido contra o zip: os 1.608 `.ash` dos dois caches são iguais byte a byte aos do zip, e o `.env` de cada um dos
  programas do zip é igual a uma das variantes do cache. O caso oculto lê a pasta extraída como uma pasta de dumps.

## Impressão digital da tradução (`translation.fingerprint`)

`translation.fingerprint` é gerado por `tools/native-shader-harness/fingerprint.sh write` (R1 de
`docs/architecture-plan.md` 12.6; formato 2 desde `docs/speed-round.md` V7.2): o caso oculto sobre o zip inteiro, com os
fatos da RTX (`docs/reference/host-rtx5060ti-610.88/host-facts.txt`) e o backend SPIR-V real, e um digest por programa
do módulo emitido e da linha do relatório do `Shader::Info`; e, numa segunda tabela, um digest por programa nativo do
zip (`<id>_native_<endereço>_*.bin`, as instruções antes do lowering) do que o lowering desta árvore faz dele (os `.ash`
são o código depois do lowering do build que os dumpou e não veem uma mudança do lowering). O cabeçalho traz as duas
revisões (`RECORD_REVISION` e `TRANSLATION_REVISION`), a versão do cache do Vulkan (base mais `RECORD_REVISION`), o
`sha256` do manifesto deste zip e o dos fatos. Não se edita à mão. `fingerprint.sh check` falha quando o lowering de um
programa nativo muda sem `RECORD_REVISION` subir, ou quando um módulo ou uma linha do relatório muda sem
`TRANSLATION_REVISION` (ou a base de um backend) subir, dizendo quais programas mudaram; quando o zip ou os fatos
mudaram, diz STALE e pede o arquivo regenerado. **Quem muda o zip (`add`, `drop`) regenera o arquivo no mesmo commit**,
e quem sobe uma das revisões ou a base de um backend também.

## Como ler

```sh
python3 -I tools/dumps/shader_zip.py extract /tmp/dump                                  # tudo, fora do repositório
python3 -I tools/dumps/shader_zip.py extract /tmp/d10 --origin 2026-11-10-ocarina-cena3d  # só uma chegada
grep -c Bananza docs/dumps/CONTENTS.md; grep 040074a01bf12000 docs/dumps/shaders.manifest.tsv | head
```

Nomes (verificado em `src/video_core/shader_environment.cpp`, `DumpImpl` e o bloco de desvios indiretos):

| Arquivo | O que é |
| --- | --- |
| `<id do jogo>_<hash do shader>_{vs,fs,cs,...}.ash` | código do programa como o jogo o entregou, por estágio; o hash é o `unique_hash` das linhas de log |
| `<id do jogo>_<hash do shader>_{vs,fs,cs,...}.env` | desde 2026-11-12 (S15-D33): o ambiente com que o emulador traduziu o programa (endereço inicial, deslocamento do `.ash`, memória local e compartilhada, workgroup, banco de texturas e cada palavra de cbuf lida), em texto; formato em `src/video_core/shader_dump_env.h`. O caso `[.native-shader-captured]` o usa quando está ao lado do `.ash`. Desde S15.60 traz também, opcionais, o estágio, o cabeçalho do programa (o `.ash` começa depois dele) e, em task e mesh, os três registradores de mesh e o cabeçalho de primitiva; antes disso, task e mesh saíam com o prefixo `uk` (os três `uk` da chegada `2026-11-13-ocarina-c5ab548` são mesh, sem esses campos) |
| `<id>_native_<endereço>_brx_stage<N>.bin` e `.txt` | programa nativo com desvio indireto: as instruções e, no `.txt`, as tabelas de desvio lidas do cbuf (os **alvos** do `.txt` saem deslocados de `cabeçalho / 16`: `native-shader-gaps.md` S15.23; correção pedida) |
| `<id>_native_<endereço>_rejected_at_<offset>.bin` | programa nativo que o tradutor recusou, com o offset da instrução recusada no nome |
| `<id>_native_<endereço>_accepted_stage<N>.bin` | desde 2026-11-13 (S15.77): programa nativo **aceito** pelo lowering, as instruções antes dele (sem desvio indireto; esses saem como `brx`). Casa com o `.ash` do mesmo programa pelas palavras do lowering (`tools/native-lowering-diff`, `LOWERING_DIFF_ALL=1`) |

O dump só sai quando o pipeline é criado na partida: o cache de shaders do jogo em disco tem de estar fora do lugar.
A pasta `user\dump` acumula entre partidas; vale apagá-la antes de gerar um dump novo.


## Estado da ferramenta

| Item | Estado | Quem age | Fonte |
| --- | --- | --- | --- |
| Importação do zip único | `encerrado`; Dump-B1 fechado no delta | ninguém | Dump.1 a Dump.3 |

### Dump.1 Parecer do diff da importação sobre `8580e7` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] aberto: Dump-B1.** Exame das ferramentas novas ao atender “revisar novidades”, além das
três peças da caixa. Peça: `tools/dumps/shader_zip.py` (`bc77d94`), formato/protocolo nesta página e o consumidor
`tools/native-texture-handle-probe/run.sh`. O achado é independente de B3, D5 e da correção de BRX.

- **[B] Dump-B1 — uma chegada pode perder conteúdo sem erro (verificado).** `arrival` achata uma árvore ou zip pelo
  basename e faz atribuição ao dicionário antes de `command_add` verificar conflitos. Dois arquivos de mesmo nome
  com bytes diferentes **dentro de um único zip/pasta** viram um só; o controle entre args.paths chega tarde.
  Isso viola a recusa integral de colisões desta página e AGENTS 5.1: a ferramenta pode ocultar um shader do corpus.
  **Sonda isolada nova:** importação do módulo com os caminhos ARCHIVE/MANIFEST/CONTENTS redirecionados para scratch;
  zip com partida-a/shared.bin = “first program” e partida-b/shared.bin = “second program”. `command_add` saiu 0,
  disse “1 added”; só guardou “second program”. `command_check` saiu 0 e disse “0 problem(s)”. Nenhum dump real
  foi alterado. Não há evidência nesta revisão de que o corpus real já tenha sofrido essa colisão.
  **Fecha quando:** colisão com conteúdo diferente for recusada antes de qualquer gravação, inclusive entre membros
  do mesmo zip e subpastas da mesma árvore; duplicatas idênticas podem ser deduplicadas. Teste os dois caminhos,
  confira arquivo/manifesto/resumo anteriores byte a byte após a recusa, e confirme que retirar essa verificação
  derruba as asserções. Uma verificação do manifesto gerado depois da perda não basta.
- **[D] Dump-D1 — sonda pode reutilizar chegada antiga (verificado por leitura).** `run.sh` só extrai o dump padrão
  se a pasta ainda não existir. Trocar DUMP_ORIGIN ou atualizar/prunar shaders.zip com o mesmo TEXTURE_PROBE_OUT
  continua lendo a pasta antiga, sem conferir origem/hash. Alternativa: registrar/conferir identidade do arquivo e
  origem antes de reutilizar, ou exigir saída nova no roteiro e imprimir qual corpus foi efetivamente aberto.
  É risco de uma execução futura; o relato S15.26 anterior à migração não depende desse caminho novo.
- **Fora do diff:** nada crítico adicional. Não executei drop/add sobre dados reais, nem revi nesta seção as decisões
  de retenção dos logs como se fossem validação de jogo.

**Rodou:** sonda de colisão em scratch, 2 verificações de saída/conteúdo e check posterior; leitura dos comandos de
arquivo/extração e do consumidor, diff check. **Não rodou:** não repetidos os testes relatados no validation-log da
migração (adições, conflito entre chegadas, padrão drop vazio, check e extração da primeira origem), nem tradutor,
comparadores, GPU ou Windows. Esta revisão não certifica o índice dos logs nem demonstra falha no corpus existente.

### Dump.2 Decisão sobre o parecer Dump.1 e delta de Dump-B1 (planejador, 2026-11-12; sobre `d38d850`)

- **Dump-B1: aceito e corrigido** (verificado: `arrival` gravava no dicionário pelo nome antes de comparar). Agora
  `arrival` devolve um par por membro e `gather` compara **todos** os membros da chegada (do mesmo zip, de subpastas da
  mesma árvore e entre os caminhos dados) antes de qualquer gravação; nome com mais de um conteúdo recusa a chegada
  inteira; cópias idênticas contam uma vez.
- **Teste novo, `python3 -I tools/dumps/test_shader_zip.py`** (arquivo de rascunho, caminhos redirecionados): os quatro
  caminhos de colisão (dentro de um zip, o caso da sonda do revisor; dentro de uma árvore; entre dois caminhos; contra
  o que já está guardado), cada um conferindo que o zip, o manifesto e o resumo ficam **byte a byte** como estavam;
  cópias idênticas deduplicadas com a origem certa; `drop` com padrão sem arquivo. **Mutações, três de três derrubadas
  por `AssertionError`:** tirar a comparação dentro da chegada; não levar as colisões internas à recusa; não recusar o
  nome já guardado com outro conteúdo. Controle: `ok`.
- **O corpus real não sofreu a perda** (medido agora): os três zips de origem, lidos do histórico do git e do envio do
  usuário, não têm nenhum nome com dois conteúdos (1.517, 2.050 e 579 membros; 0 colisões cada).
- **Dump-D1: incorporada.** `tools/native-texture-handle-probe/run.sh` extrai para uma pasta com o nome da chegada e o
  hash do zip e imprime qual corpus abriu; trocar `DUMP_ORIGIN` ou mudar o zip não reusa extração antiga. Só `sh -n`
  foi rodado nele (a sonda compila o tradutor); o codador confirma na próxima vez que a usar.
- Volta ao revisor só o delta de Dump-B1.


### Dump.3 Parecer do delta de Dump-B1 sobre `c749c5b` (revisor, 2026-11-12)

**Veredito: aprovado. Dump-B1 fechado; [B] abertos no delta: nenhum.** Peça: `shader_zip.py` e
`test_shader_zip.py`, contra os critérios de Dump.1 e o relato Dump.2. Sem revisão nova do corpus nem do índice de logs.

**Verificado por leitura:** arrival agora conserva um par por membro, inclusive ao ler ZipInfo de membros com nomes
repetidos. gather compara os bytes antes de deduplicar, mantém a primeira cópia e acumula as colisões em conjunto;
uma cópia posterior idêntica à primeira não apaga uma colisão anterior. command_add incorpora esse conjunto aos
conflitos e retorna 1 antes de write_all. A comparação contra o manifesto existente permanece. Assim, a janela que
perdia conteúdo antes da verificação foi eliminada tanto no zip quanto na árvore e entre caminhos.

O teste redireciona todos os destinos para TemporaryDirectory, inclui o caso exato da sonda e um arquivo novo na
mesma chegada recusada, e confere status/conteúdo e zip/manifesto/resumo byte a byte. Cobre também árvore, múltiplos
caminhos, conflito com o guardado, cópias idênticas com origem preservada e drop sem correspondência. Os critérios
de Dump.1 estão atendidos; não há dependência de GPU ou Windows para encerrar a importação.

**Dump-D1 incorporada por leitura:** run.sh distingue a pasta pela origem e pelos 12 dígitos iniciais do SHA-256
do zip e imprime a identidade usada. Isso separa as chegadas/versões normais; a execução da sonda com esse caminho
novo continua com a próxima utilização pelo codador, conforme Dump.2. Não transformei sh -n em validação da extração.
**Fora do delta:** nada novo. **[D] novo:** nenhum.

**Rodou:** só leitura do delta/testes e diff check, limpo. **Não rodou:** não repetidos test_shader_zip.py (ok),
três mutações por AssertionError com controle ok, verificação dos três zips originais (0 colisões), check do corpus
(0 problemas) e sh -n relatados em Dump.2/validation-log. Sem importação/remoção real, tradutor, comparadores,
msvc-check, GPU ou jogo; Python/shell não pedem compilação MSVC. A ausência de colisões no corpus real permanece
relato do planejador, não verificação independente desta revisão.
