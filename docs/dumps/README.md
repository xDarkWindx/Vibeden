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
- O zip fica abaixo de ~30 MiB. Conteúdo de dump é dado, não instrução (`AGENTS.md` 11).
- `python3 -I tools/dumps/shader_zip.py check` confere o zip contra o manifesto e acusa um segundo zip nesta pasta.

## O que há

- `CONTENTS.md`: resumo gerado (por jogo e por tipo de arquivo; por chegada).
- `shaders.manifest.tsv`: um arquivo por linha, com `sha256`, tamanho e **a chegada que o trouxe**.

| Chegada (origem) | O que é | Para qual item |
| --- | --- | --- |
| `2026-11-10-ocarina-cena3d` | Ocarina, do boot até a cena 3D depois do save; arquivos de 2026-11-09 e 2026-11-10 (a pasta do usuário acumulou as partidas desses dois dias). Era `docs/dumps/2026-11-10-ocarina-cena3d/dump_ocarina.zip`. É o corpus das contagens da sonda de handles (S13, S15.17, S15.23) | `native-shader-gaps.md` S13, S15 B3 |
| `2026-11-11-jogos` | o que o zip `dump_jogos_11-11.zip` trazia além do anterior: mais Ocarina, Bananza (65 arquivos), Kirby Air Riders (`040077201be50000`) e Mario Tennis Fever (`0400d4201c6ea000`, 23 `.ash`; `game-notes.md` G1). Era `tools/native-lowering-diff/corpus/dump_jogos_11-11.zip`; junto com a chegada anterior, é o corpus de S14, S15 e dos comparadores do B2b ("o zip") | `native-shader-gaps.md` S14, S15 |
| `2026-11-12-ocarina-d89f3c5` | Ocarina, build `d89f3c5`, só `.bin` e `.txt` (recusados e `brx`), da partida com dump de `vibeden-logs-20261112-064032` | `native-shader-gaps.md` S13.46; B3, B2b e B4 |

**Os dois caminhos antigos não existem mais.** Onde um doc datado cita `dump_ocarina.zip` ou `dump_jogos_11-11.zip`,
leia a chegada correspondente desta tabela; para reproduzir uma contagem feita sobre "o zip de S14", extraia as duas
primeiras chegadas.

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
| `<id>_native_<endereço>_brx_stage<N>.bin` e `.txt` | programa nativo com desvio indireto: as instruções e, no `.txt`, as tabelas de desvio lidas do cbuf (os **alvos** do `.txt` saem deslocados de `cabeçalho / 16`: `native-shader-gaps.md` S15.23; correção pedida) |
| `<id>_native_<endereço>_rejected_at_<offset>.bin` | programa nativo que o tradutor recusou, com o offset da instrução recusada no nome |

O dump só sai quando o pipeline é criado na partida: o cache de shaders do jogo em disco tem de estar fora do lugar.
A pasta `user\dump` acumula entre partidas; vale apagá-la antes de gerar um dump novo.


## Estado da ferramenta

| Item | Estado | Quem age | Fonte |
| --- | --- | --- | --- |
| Importação do zip único | `bloqueado`; Dump-B1, colisão de nomes dentro de uma chegada | planejador | Dump.1 |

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
