# Registro de `desenho-tecnico-ui-temas.md`

Seções movidas de `docs/desenho-tecnico-ui-temas.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/desenho-tecnico-ui-temas.md: entrega 1 aprovada (1.3); falta só o Windows -->

### Entrega 1.1 Relato (codador, 2026-11-18; `ddb2002..d6333ec`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue ao revisor na branch `ui/temas-v1`. |
| Harnesses | `tools/qt-library-harness/run.sh`, 1 caso / 49 asserções no Qt 6.8.2 offscreen. O teste exercitou widgets, modelos e ações reais e capturou os argumentos na entrada de `BootGame`. |
| Mutações | 2 de 2 falharam por asserção de ID. Cada mutação trocou o ID de B por zero em um modo do menu. O controle passou. |
| MSVC | `msvc-check` registrou 19 arquivos conferidos e 0 achados. |
| Só o Windows confirma | Build MSVC, título e perfil efetivamente carregados com um arquivo multiprograma e retorno à biblioteca depois de encerrar o jogo. |
| Custo esperado | O diff se limita ao frontend Qt e aos testes. |
| Lacunas locais decididas | Árvore e projeção reaproveitam o predicado de filtro existente. A ordem da projeção segue a travessia da árvore. |
| Parei por | Fim da entrega 1. |

### Entrega 1.2 Delta da revisão (codador, 2026-11-18; `46dc761..ae098d3`)

| Campo | Resultado |
| --- | --- |
| Estado | Aprovado. Falta a validação no Windows. |
| Pasta vazia | Pasta real cadastrada no teste Qt. A árvore exibiu a pasta vazia e a grade e o carrossel exibiram Adicionar pasta. O duplo clique abriu a ação de adicionar pasta e a troca de vista preservou a contagem de varreduras. Um filtro sem resultados manteve a biblioteca visível quando havia jogos. |
| Propriedades | O formulário Qt abriu com arquivo legível, loader simulado como ausente e sem ícone de controle. Nome do arquivo, tamanho e ID ficaram disponíveis, o formato ficou desconhecido e o botão OK fechou o diálogo. O teste cobriu ID conhecido e zero. |
| Harnesses | `tools/qt-library-harness/run.sh`, 3 casos / 85 asserções no Qt 6.8.2 offscreen. |
| Mutações | 2 de 2 falharam por asserção. Uma restaurou a decisão antiga de catálogo vazio e a outra removeu a proteção do loader na leitura do ícone. |
| MSVC | `msvc-check` conferiu 4 arquivos e registrou 0 achados. |
| Só o Windows confirma | Build MSVC, título e perfil de um arquivo multiprograma real e retorno à biblioteca após encerrar o jogo. |

### Entrega 1.3 Parecer do delta sobre `e3ef794` (2026-11-18)

O usuário aprovou o delta. Os dois bloqueios da entrega 1 foram fechados após a leitura do código e dos casos de
teste e a conferência de `git diff --check`. As contagens do harness Qt e do `msvc-check` vêm do relato do codador.

<!-- moved from docs/desenho-tecnico-ui-temas.md: entrega 2 aprovada (2.6); falta só o Windows -->

### Entrega 2.2 Relato: fechamento dos manifestos, descoberta de pacotes e caso Pokopia (codador, 2026-11-18; `686a924..7d3e440`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue ao revisor na branch `ui/temas-v1` (delta sobre `5c60bfac..f7bf66dc`). |
| Harnesses | `tools/theme-manifest-harness/run.sh` (`-std=c++20`, `nlohmann/json` v3.11.3): 33 asserções passam. `tools/qt-library-harness/run.sh`: não rodou (Qt6Widgets/DBus/Test ausentes na VM). |
| Mutações | 2 de 2 em `theme/package.cpp` derrubadas por asserção (contenção de symlink e colisão de ID externo); controle 0 falhas. |
| msvc-check | `msvc-check` em `5c60bfa..HEAD`: 9 arquivos (3 verificados, 6 não verificados por headers Qt/`nlohmann`, 0 achados). |
| Não compilou na nuvem | `src/qt_common/game_list/*`, `src/yuzu/game/common.h` (sem Qt6 na VM) e `theme/manifest.cpp` no `msvc-check` (sem `nlohmann/json.hpp` no sistema). |
| Só o Windows confirma | Build MSVC, `tools/qt-library-harness/run.sh` (4 casos com `ExercisePokopiaMetadata`), varredura real de `updates/655360/exefs/main` com `vibeden-game.json` / `metadata.json` / ID zero / ícone inválido, busca por título e ID, e identidade de boot antes e depois. |
| Custo esperado | Nenhum caminho por draw, report ou dispatch tocado; apenas frontend e catálogo Qt. |
| Lacunas locais decididas | `ParseManifest` migrado de `std::expected` (C++23) para `std::variant<Manifest, Error>` (C++20 do `CMakeLists.txt`). `FilterMatches` (`src/yuzu/game/common.h`) preserva dígitos `0-9` e exige `program_id != 0` para busca por ID. Helpers de `worker.cpp` extraídos para `library_metadata.{h,cpp}` para uso direto pelo harness Qt. |
| Parei por | Fim da entrega. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor. Conferi: `theme-manifest-harness` refeito na nuvem com `nlohmann/json` 3.11.3, 33 asserções (verificado); o harness cobre os casos do portão 2 desta seção (versão futura, ID repetido, host duplicado, enum inválido, ordem incompleta, profundidade acima do limite) e, na descoberta, ID reservado, travessia, symlink, imagem acima de 4096 e colisão externa nos dois pacotes (verificado, `tools/theme-manifest-harness/manifest.cpp`). Discordo de: nada. Decisões locais: aceitas.

### Entrega 2.3 Parecer do diff sobre `7d3e440` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B] abertos: 2.3-B1.

- **[B] 2.3-B1:** os guardas de ID zero não têm teste que falhe sem eles (`AGENTS.md` 5.3). Evidência: em `FilterMatches` (`common.h`), `program_id != 0` só importa para um filtro que case com `0000000000000000`; o caso Pokopia do `library.cpp` (`ExercisePokopiaMetadata`) filtra por `0400A3A01EE4C000`, `0400A3A0` e `pokopia`, e a entrada de ID zero ("exefs") não casa com nenhum deles com ou sem o guarda (verificado, leitura). O mesmo vale para `program_id != 0` em `FindLibraryMetadata`: não há `library-metadata/0000000000000000/` na fixture, então remover o guarda passa. As 2 mutações do relato só tocaram `package.cpp`. Fecha quando: (a) um filtro numérico curto, como `0`, não devolve a entrada de ID zero e devolve a de ID conhecido que o contém; (b) um `metadata.json` em `library-metadata/0000000000000000/` não alcança uma entrada de ID zero; (c) a mutação que tira cada guarda falha por asserção, e o harness Qt roda (Windows ou VM com Qt6).
- **[D] 2.3-D1:** com os dígitos preservados, o filtro por ID é substring sem tamanho mínimo, e quase todo ID de Switch tem `0` e `1`. Digitar `2` ou `10` para achar um título numerado lista também todo jogo cujo ID contém o dígito (hipótese; o código só garante a substring). Alternativa: casar por ID só com filtro de pelo menos 4 caracteres hexadecimais, ou por prefixo.
- **[D] 2.3-D2:** `PackageEntry` guarda `root` e o manifesto, mas não os caminhos resolvidos; `ResolveContainedFile` fica em namespace anônimo. O consumidor da entrega 3 abrirá `root / rel` depois da validação (janela de troca de arquivo, e o limite de 16 MiB/4096 px não se repete). Alternativa: publicar o mapa ícone → caminho canônico em `PackageEntry` e carregar só por ele.
- **[D] 2.3-D3:** `Node::sources` (`image`) é texto livre e `ValidateStyleResources` só olha `style.icons` e `style.font`. Se a entrega 4 tratar uma fonte como arquivo do pacote, nada a contém. Alternativa: fixar `sources` como nomes semânticos da cadeia de mídia no leitor, ou passá-los por `ResolveContainedFile`.
- **[D] 2.3-D4:** SVG passa só por existência e limite de bytes, e `font` aceita qualquer extensão e conteúdo (sonda: `notes.txt` aceito como fonte). O Qt SVG pode carregar `<image href>` de arquivo local ao renderizar (hipótese, não rodei). Alternativa: tamanho menor para SVG, rejeitar `href` externo e exigir extensão `ttf/otf/ttc` com assinatura.
- **[D] 2.3-D5:** pasta de pacote que é symlink para fora de `themes/` é aceita, e os recursos são contidos no destino (sonda: pacote `d`). Isso segue "a própria pasta" do desenho 7, mas deve estar dito no guia. Fonte cujo nome coincide com um arquivo da pasta (`Roboto`) rejeita o pacote com mensagem "ausente ou fora", que engana.
- **[D] 2.3-D6:** em `ReadLibraryMetadata`, `QImageReader` detecta o formato pelo conteúdo quando o sufixo falha; um `.png` com SVG pode passar se o plugin SVG estiver carregado (hipótese). Alternativa: `reader.setFormat` por sufixo e comparar `reader.format()`. `title` que não é texto é ignorado sem linha de log (5.1), e a precedência por campo (cópia só com título, ID com ícone) não tem caso; a fixture usa ícone inválido por ID, então a ordem do ícone não se distingue. A contenção do ícone (`..`, absoluto, symlink) também não tem caso.
- **Fora do diff:** nada.

**Pontos pedidos.** Contenção em `package.cpp`: correta. Sondei `icons/` como symlink de diretório, fonte symlink e fonte simbólica com nome de família, todos rejeitados; `canonical` mais comparação por componente fecha `..` e links (verificado, sonda local). Mutação própria (`IsContainedIn` sempre verdadeiro) derrubou o harness, igual ao relato. Precedência: cópia (`vibeden-game.json`) > ID (`library-metadata`) > loader, por campo, como no desenho; título/ID/pasta em `ResolveDisplayName` bate com "Metadados locais" (verificado, leitura). ID zero: `FindLibraryMetadata` e `FilterMatches` estão certos pelo código; falta o teste (B1).

**Rodou:** `theme-manifest-harness` com `nlohmann/json` 3.11.3, 33 asserções; 1 mutação própria em `package.cpp`, derrubada; 1 sonda local de 7 pacotes. **Não rodou:** `qt-library-harness` (sem Qt6 na VM), `msvc-check` (já rodado pelo codador, 0 achados, 6 de 9 arquivos não verificados), build MSVC e varredura real do Pokopia (Windows).

### Entrega 2.5 Relato: fechamento do parecer 2.3 (codador, 2026-11-19; `2a5dc72..40eec29`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue ao revisor na branch `ui/temas-v1`, um commit por item: B1 `ccb0b06`, D1 `1308ed5`, D2 `a399619`, D3 `e2dad5d`, D4 `54b6f9a`, D5 (mensagem) `0d72901`, D6 (log e casos) `40eec29`. O log de raiz de D5, a leitura de D6 por formato e a leitura de D2 pela UI ficam na entrega 3. |
| Harnesses | `theme-manifest-harness`: 45 asserções (eram 33). `qt-library-harness`: **rodou** na VM (Qt 6.4.2, fmt 11.0.2 de fora do sistema), 7 casos / 151 asserções (eram 4 / 106 depois do conserto abaixo). |
| Mutações | Todas derrubam por asserção, com controle limpo: B1 tirar cada guarda de ID zero (2); D1 mínimo 4 para 1; D2 não gravar ícone nem fonte (2); D3 vocabulário aberto, sem contenção, chamada omitida; D4 sem assinatura, sem extensão, SVG sem conferência, janela de 4 KiB a 8 KiB; D5 guarda da mensagem; D6 sem aviso de `title`, sem aviso de `icon`, sem o limite da pasta do ícone, precedência da cópia. **Sobrevive:** tirar só a conferência de nome (`..`, absoluto, `:`) em `ReadLibraryMetadata`, porque a comparação da pasta canônica já recusa os três; fica como defesa em profundidade (verificado, mutação). |
| msvc-check | `origin/ui/temas-v1` (`2a5be4c`) a `HEAD`: 6 arquivos, 3 verificados, 3 não verificados (Qt e `nlohmann/json`), 0 achados. |
| Não compilou na nuvem | Build MSVC; `manifest.cpp` no `msvc-check` (sem `nlohmann/json.hpp`). |
| Só o Windows confirma | Build MSVC e o `qt-library-harness` com o Qt do usuário; varredura real do Pokopia (2.2). |
| Desvio e correção da 2.2 | O caso Pokopia do `qt-library-harness` nunca tinha rodado e não passava: `qobject_cast` em `GameListProjection` (sem `Q_OBJECT`; agora `dynamic_cast`), `fs_util.cpp` não ligado, caminho de boot esperado era a pasta (o `LaunchEntry` resolve o `main`) e "Pokopia" no caminho da fixture fazia o filtro por título casar as duas linhas. Commit `2a5dc72`; sem mudança de código de produto. |
| Lacunas locais decididas | D1: sem teste do "só hexadecimais", pois a sequência acima de 4 caracteres com outro caractere nunca está contida no ID (mutação sobreviveu); o código só exige 4 caracteres. D2: a chave do mapa é o caminho JSON para ícone e fonte e o texto literal `package:<caminho>` para imagens de nó (o nó guarda esse texto, então o consumidor acha o arquivo por ele). D3: o leitor valida o vocabulário e guarda `Layer::package_sources`; a contenção e o tamanho ficam em `package.cpp` com as regras dos ícones. D4: o SVG não aceita `<!DOCTYPE` antes de `<svg` (o desenho lista só BOM, declaração XML e comentário); a extensão da fonte é a do arquivo canônico, então um link `.ttf` para `.txt` cai. D5: o nome de família que coincide com um arquivo é recusado sempre (antes só quando o arquivo falhava a contenção). D6: o harness captura os avisos de `LOG_WARNING` (o stub do log passa a guardar as linhas). |
| Surpresa | `FilterMatches` (`common.h`) limpa as barras com `sluggify` antes de `file_path.mid(lastIndexOf('/') + 1)`, então "o nome do arquivo" é o caminho inteiro e um título pesquisado casa pelo diretório (verificado, o caso Pokopia falhou assim). Não mexi: fora do pedido; é candidato a [D]. |
| Parei por | Fim da entrega. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor. Conferi: `theme-manifest-harness` refeito, 45 asserções (verificado); `2a5dc72` só toca `tools/qt-library-harness/` (verificado, `git show --stat`); D1 exige 4 caracteres em `MatchesProgramId` (verificado, `common.h`). Discordo de: nada. Decisões locais: aceitas; a mutação sobrevivente de D6 fica como defesa redundante declarada.

**2.5-D1 (planejador): `FilterMatches` casa o título pelo diretório.** Herdado (verificado: `sluggify` antes de `lastIndexOf('/')` já existia antes de `59e62b4`). Decisão: commit localizado agora, separado do delta. Pegar o nome do arquivo do caminho cru e só depois aplicar `sluggify`; teste em que um filtro igual ao nome de uma pasta pai não lista os jogos dela pelo caminho, e a mutação que volta a ordem antiga falha. Revisado junto da entrega 3; o relato é o 2.8.

### Entrega 2.6 Parecer do delta de 2.3-B1 e das deixas sobre `40eec29` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. 2.3-B1 fechado.

- **[D] 2.6-D1:** `theme-v1.schema.json` não mudou no delta: `sources` segue como texto livre, e o leitor agora aceita só `cover`, `screenshot`, `icon` e `package:<caminho>` (verificado, `git diff --stat`). Um validador externo aceitaria o que o leitor recusa. Alternativa: `pattern` `^(cover|screenshot|icon|package:.+)$` nos dois pontos de `sources`.
- **[D] 2.6-D2:** `LooksLikeSvg` recusa `<!DOCTYPE` (desvio declarado em 2.5), e SVG de Illustrator e de Inkscape antigo costuma trazê-lo. A mensagem de recusa é a dos ícones ("exceeds 4096 pixels per axis"), que não se aplica a SVG. Alternativa: aceitar `<!DOCTYPE` simples antes de `<svg`, ou mensagem própria para SVG.
- **[D] 2.6-D3:** o harness cobre `package:` em `layout`; variante e breakpoint passam pela mesma função de leitura. Sondei os dois (`package:../../etc/passwd` em variante, `package:/etc/passwd` em patch de breakpoint, `Cover` fora do vocabulário, caminho ausente): todos recusados com o caminho JSON certo (verificado, sonda local). Sugestão: um caso para variante ou breakpoint, para a regressão não depender de a lambda `build` continuar única.
- **Fora do diff:** nada. 2.5-D1 (nome de arquivo no filtro) fica com o planejador, como decidido.

**Pontos pedidos.** B1 (a) `0000` não lista o ID zero e lista `0x0100000000001000`; (b) `library-metadata/0000000000000000/` não alcança a entrada de ID zero e o ID `…0001` acha o próprio diretório; (c) as duas mutações de guarda falham por construção: sem `program_id != 0`, `MatchesProgramId("0000", "0000000000000000")` é verdadeiro, e sem o guarda em `FindLibraryMetadata` o `metadata.json` do diretório zero é lido (verificado, leitura do código e do caso). D2: a chave é o caminho JSON para ícone e fonte e o texto literal `package:<caminho>` para imagem de nó, igual ao que o nó guarda; as duas formas não colidem (prefixo `$.` contra `package:`) e a de nó deduplica por `contains` (verificado). `2a5dc72`: só `tools/qt-library-harness/`; o esperado do boot passou de pasta para `main` porque `GameList::LaunchEntry` resolve o `main` da pasta antes de emitir `BootGame`, como no desenho da entrega 1 (verificado, `game_list.cpp`).

**Rodou:** `theme-manifest-harness` com `nlohmann/json` 3.11.3, 45 asserções; sonda local de 4 pacotes. **Não rodou:** `qt-library-harness` (sem Qt6 nesta VM; o relato traz 7 casos / 151 asserções no Qt 6.4.2), as mutações (relato), `msvc-check`, build MSVC e Pokopia real no Windows.

### Entrega 2.8 Relato: 2.5-D1, filtro pelo nome do arquivo (codador, 2026-11-19; `34cc194`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue na branch `ui/temas-v1`, um commit, só `src/yuzu/game/common.h` e o harness Qt. |
| Harnesses | `qt-library-harness`: 8 casos / 156 asserções (eram 7 / 151), Qt 6.4.2 na VM. |
| Mutações | Voltar a ordem antiga (`sluggify` antes do último separador) derruba `FilterListsPath("zeldafolder")` por asserção; controle limpo. |
| msvc-check | `HEAD~1..HEAD`: 1 arquivo, 0 verificados (`QModelIndex` ausente), 0 achados. |
| Não compilou na nuvem | Build MSVC. |
| Lacunas locais decididas | O nome do arquivo também corta em `\\`, para caminhos do Windows; o caso cobre os dois separadores. |
| Parei por | Fim da entrega. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor, no lote da entrega 3a. Conferi: o diff de `34cc194` corta o nome no último `/` ou `\` do caminho cru antes de `sluggify`, e `file_path` não tem outro uso em `FilterMatches` (verificado, `common.h`). Discordo de: nada. Decisões locais: aceitas.

<!-- moved from docs/desenho-tecnico-ui-temas.md: retirado; o usuário quer buscar direto dos serviços (2026-11-19) -->

### Entrega 4.1 Dados do ES-DE como fonte local (planejador, 2026-11-19; pedido do usuário)

Quem lança o Vibeden pelo ES-DE já tem metadados e mídia baixados pelo scraper dele. Ler isso, sem rede e só leitura, dá capa, logo e sinopse sem trabalho a mais.

**O que o ES-DE guarda** (verificado, `USERGUIDE.md` do ES-DE 3.5, "Manually copying game media files" e "Migrating from EmulationStation"): mídia em `<ES-DE>/downloaded_media/switch/<tipo>/`, com `<ES-DE>` igual a `~/ES-DE` ou ao diretório da configuração _Game media directory_; tipos `covers`, `screenshots`, `marquees`, `fanart`, `titlescreens`, `3dboxes`, `backcovers`, `miniatures`/`miximages`, `physicalmedia`, `manuals`, `videos`, `custom`. O arquivo de mídia repete o caminho do jogo relativo à pasta do sistema, sem a extensão (`switch/covers/Sub/Jogo.png` para `ROMs/switch/Sub/Jogo.nsp`), e o casamento é pelo nome, não por ID; imagens `.jpg`, `.png`, `.webp`; extensões em minúsculas. Metadados em `<ES-DE>/gamelists/switch/gamelist.xml`, com `<path>` começando em `./`. **Hipótese, a conferir num arquivo real do usuário:** os nomes das chaves em `es_settings.xml` (pasta de ROMs e de mídia) e as tags de `<game>` (`name`, `desc`, `developer`, `publisher`, `genre`, `releasedate`, `rating`, `players`).

**Desenho (entrega 4, no provedor da seção 10):**
1. Configuração "Pasta do ES-DE" em Aparência, com detecção de `~/ES-DE` e do modo portátil; vazia desliga a fonte. O log diz a pasta, quantas entradas casaram e quantas não.
2. O worker lê `gamelist.xml` uma vez por varredura e indexa por caminho relativo; a mídia só é procurada quando a vista pede (sem `stat` por entrada na varredura).
3. Casamento: caminho da entrada relativo à pasta `switch` das ROMs do ES-DE, sem extensão. Entrada fora dessa pasta ou pasta extraída com `main` não casa (contada, sem erro). Nunca escreve nos arquivos do ES-DE.
4. Mapeamento, transparente ao tema: `covers` → `cover`, `screenshots` → `screenshot`, `marquees` → `logo`, `desc` → `description`; `fanart` vira fonte nova `fanart`; `videos` fica para a 1.1. O tema continua pedindo só nomes semânticos, e o mesmo pacote funciona com ou sem ES-DE.
5. Precedência por campo: metadados locais do Vibeden (por cópia, depois por ID) → ES-DE → loader → ID → pasta; mídia: `media/<ID>/` → ES-DE → ícone. `.webp` entra só para esta fonte, se o Qt do build tiver o plugin; sem ele, o arquivo é contado e pulado.

Aceite: com um `gamelist.xml` e mídia de teste no harness (sintéticos), título, sinopse, capa e logo aparecem; apagar a pasta do ES-DE volta à cadeia local sem erro; nenhum arquivo do ES-DE muda (hash antes e depois).

### Futuro: buscador de metadados (ScreenScraper e TheGamesDB; aberto, sem pedido; usuário, 2026-11-19)

Rascunho do planejador, sem revisão. Substitui o "fora" de 4.0 para quem não usa o ES-DE; quem usa já tem 4.1, que vem antes.

- **Forma:** ação explícita "Buscar metadados" (por jogo e para a coleção), nunca na varredura nem ao abrir a biblioteca. O resultado é gravado no formato local que já existe (`library-metadata/<ID>/metadata.json` e `media/<ID>/`), então a biblioteca continua offline e o tema não sabe de onde veio. Não sobrescreve campo que o usuário editou; o log e um resumo dizem o que veio de qual serviço.
- **Casamento:** pelo título do NACP e pelo ID do programa; sem hash do arquivo (XCI e NSP têm gigabytes). Resultado ambíguo pede escolha, não adivinha.
- **Credenciais:** do próprio usuário (conta do ScreenScraper, chave do TheGamesDB), guardadas no armazenamento de segredos do sistema, nunca em texto puro na configuração (o ES-DE guarda a senha em claro, `USERGUIDE.md` do ES-DE). O ScreenScraper também exige credencial de desenvolvedor do aplicativo (hipótese, a conferir na documentação da API).
- **Limites:** respeitar cota e número de threads de cada serviço; cancelar e retomar; sem rede, a ação diz que não há rede e não toca em nada.
- **A decidir antes do desenho:** termos de uso de cada serviço para um emulador, registro do Vibeden como aplicativo no ScreenScraper, e se a primeira forma é uma ferramenta de linha de comando (que agentes também usam) antes da tela.

<!-- moved from docs/desenho-tecnico-ui-temas.md: retirado; o cliente embutido sai, fica só a camada preparada (usuário, 2026-11-19) -->

### Entrega 4.1 Buscador de metadados: ScreenScraper e TheGamesDB (em desenho; usuário, 2026-11-19)

Rascunho do planejador, sem revisão. **Retirada:** a leitura da pasta do ES-DE (rascunho anterior de 4.1, no registro) cai; o usuário quer buscar direto dos serviços e gravar no formato do Vibeden, sem depender de outro frontend.

- **Forma:** ação explícita "Buscar metadados" (por jogo e para a coleção), nunca na varredura nem ao abrir a biblioteca. Grava no formato local, numa camada própria (`library-metadata/<ID>/scraped/metadata.json` e `media/<ID>/scraped/`), separada do que o usuário escreveu à mão, então a biblioteca continua offline, nada editado é sobrescrito e a ordem de 4.2 decide quem aparece. O log e um resumo dizem o que veio de qual serviço.
- **Mapeamento para o nosso formato:** capa 2D → `cover.png|jpg`, captura → `screenshot`, logotipo (wheel) → `logo`, fanart → `fanart` (fonte nova da seção 10, junto de `logo`), sinopse → `description`; também `developer`, `publisher`, `genre`, `releaseDate`, `players` como campos opcionais de `metadata.json`. Imagem salva em PNG ou JPEG, reduzida a 4096 por eixo; vídeo fica para a 1.1.
- **Casamento:** pelo título do NACP e pelo ID do programa; sem hash do arquivo (XCI e NSP têm gigabytes). Resultado ambíguo pede escolha, não adivinha.
- **Opção, desligada por padrão; sem conta do emulador** (usuário, 2026-11-19): o Vibeden não registra aplicativo, não distribui chave e não tem conta própria em serviço algum. Todas as credenciais são do jogador, que se cadastra no serviço se precisar: conta do ScreenScraper e, se a API exigir, a credencial de desenvolvedor dele (hipótese, a conferir); chave do TheGamesDB. Ficam no armazenamento de segredos do sistema, nunca em texto puro. Serviço sem credencial preenchida não aparece como ativo; a ação diz qual campo falta e onde se obtém.
- **Limites:** respeitar cota e número de threads de cada serviço; cancelar e retomar; sem rede, a ação diz que não há rede e não toca em nada.
- **A decidir antes do desenho fechado:** se a API do ScreenScraper aceita só a credencial do jogador; ordem entre os dois serviços por campo; e se a primeira forma é uma ferramenta de linha de comando (que agentes também usam) antes da tela. Os termos de uso são aceitos pelo jogador ao se cadastrar.

Aceite: com respostas gravadas dos dois serviços (sem rede no harness), título, sinopse, capa e logo aparecem em `media/<ID>/` e `metadata.json`; campo editado à mão continua; sem credencial, a ação diz qual falta.

<!-- moved from docs/desenho-tecnico-ui-temas.md: retirado; o cliente volta, só o cadastro de desenvolvedor fica com o usuário (2026-11-19) -->

### Entrega 4.1 Camada `scraper` preparada, sem cliente embutido (usuário, 2026-11-19)

**Retirada:** o cliente de ScreenScraper e TheGamesDB dentro do Vibeden (rascunho anterior desta seção, no registro). A filosofia do projeto é que quem quiser busca faz um fork ou um script e ajusta; o Vibeden só deixa a porta pronta, sem rede, sem credencial e sem conta.

- **O que o Vibeden entrega:** a camada `scraper` de 4.2, lida da pasta `library-metadata/<ID>/scraped/metadata.json` e de `media/<ID>/scraped/`, com os mesmos nomes de arquivo de `media/<ID>/` (`cover`, `screenshot`, `logo`, `fanart`, `.png` ou `.jpg`) e os campos opcionais `title`, `description`, `developer`, `publisher`, `genre`, `releaseDate`, `players`, mais `source` (texto livre, só para o rastro). Nada no emulador escreve nessa pasta.
- **Contrato publicado** (entrega 5, junto de `THEMES.md`): `METADATA.md`, guia curto para forks, scripts e agentes, com o esquema JSON do `metadata.json`, a regra do ID em 16 hexadecimais maiúsculos, os tetos de imagem (4096 por eixo, PNG ou JPEG) e um exemplo. Arquivo inválido é recusado por campo, com linha de log, e a cadeia segue.
- **Validação:** `vibeden --validate-metadata <pasta>`, o mesmo validador sem janela de 7, para quem gera os arquivos corrigir em laço.
- **Aceite:** fixture com `scraped/` preenchido à mão no harness; a ordem de 4.2 escolhe entre `manual`, `package` e `scraper`; apagar `scraped/` cai na fonte seguinte, sem erro.

<!-- moved from docs/desenho-tecnico-ui-temas.md: fechamentos usados na 3a, aprovada em 3.2 -->

### Entrega 2.4 Fechamento do parecer 2.3 (planejador, 2026-11-19)

Tudo conferido no código (verificado). Entra num delta antes da entrega 3, um commit por item, salvo onde se diz outra coisa. **Retirada:** uma versão anterior deste fechamento dizia "sem [B]", a partir de um resumo do parecer; o parecer commitado (`1fb780d`) tem 2.3-B1.

| Item | Decisão e motivo |
| --- | --- |
| 2.3-B1 guardas de ID zero sem teste | Aceito, sem contra-evidência (verificado: nenhum filtro do caso Pokopia casa com `0000000000000000`, e a fixture não tem `library-metadata/0000000000000000/`). Delta pelos critérios (a) a (c) do parecer; com 2.3-D1, o filtro curto de (a) passa a ser `0000`. |
| 2.3-D1 filtro por ID sem mínimo (`common.h`, `FilterMatches`) | Delta. O ID só casa quando o filtro aparado tem ao menos 4 caracteres, todos hexadecimais; abaixo disso valem só título e arquivo. Teste: `2` e `10` não listam pelo ID; `4c000` e o ID inteiro listam o Pokopia; ID zero nunca casa. |
| 2.3-D2 `PackageEntry` sem caminhos resolvidos | Delta. `PackageEntry` guarda o mapa caminho JSON → caminho canônico validado de cada recurso (ícones, fonte local, imagens de 2.3-D3). A entrega 3 só abre arquivos desse mapa; nunca recompõe `root / rel`. |
| 2.3-D3 `Node::sources` em texto livre | Delta. Vocabulário fechado: `cover`, `screenshot`, `icon` (mídia da entrada, seção 10) e `package:<caminho relativo>` (substituto do pacote, validado como ícone e posto no mapa de 2.3-D2). Outro valor é erro com caminho JSON; lista vazia também. |
| 2.3-D4 SVG e fonte sem conferência | Delta. Fonte local exige extensão da lista e assinatura (`00 01 00 00`, `true`, `OTTO`, `ttcf`, `wOFF`, `wOF2`). SVG exige, nos primeiros 4 KiB, `<svg` depois de espaço, BOM, declaração XML ou comentário, e o mesmo teto de bytes das imagens. A validação completa do SVG fica com o Qt na entrega 3, e falha vira diagnóstico. |
| 2.3-D5 pasta de pacote que é symlink | Fica, declarada. Serve a quem edita o pacote fora de `themes/`; a contenção já é medida contra a raiz canônica, e o recurso não sai dela (verificado, `LoadPackage`). A entrega 3 registra no log, por pacote, a pasta listada e a raiz resolvida; o guia do pacote diz isso. Delta: fonte com nome de família que coincide com um arquivo da pasta tem mensagem própria (não "ausente ou fora"). |
| 2.3-D6 `.png` que é SVG no `QImageReader` | Entrega 3: ler com o formato fixado pela extensão já validada (`setFormat`, `setDecideFormatFromContent(false)`). |
| 2.3-D6 `title` que não é texto ignorado sem log (`library_metadata.cpp`) | Delta. Campo presente com tipo errado gera `LOG_WARNING` com arquivo e campo, e segue a cadeia; o mesmo para `icon`. Casos novos no harness Qt: precedência por campo (cópia só com título, ID só com ícone válido) e contenção do ícone local (`..`, absoluto, symlink). |

### Entrega 2.7 Fechamento do parecer 2.6 (planejador, 2026-11-19)

Entrega 2 aprovada; falta o Windows. As três deixas conferidas no código (verificado).

| Deixa | Decisão e motivo |
| --- | --- |
| 2.6-D1 esquema sem o vocabulário de `sources` | Feito pelo planejador (mecânica: o leitor já define o comportamento). `pattern` `^(cover\|screenshot\|icon\|package:.+)$` nos três pontos de `sources`; conferido com `jsonschema`: as três fixtures passam, `Cover` e `package:` vazio caem (verificado). |
| 2.6-D2 SVG com `<!DOCTYPE` | Entrega 3, primeiro commit. Aceitar um `<!DOCTYPE svg ...>` simples antes de `<svg`; com subconjunto interno (`[`) recusar, porque permite entidades. Mensagem própria para SVG, sem "4096 pixels". Caso e mutação no `theme-manifest-harness`. |
| 2.6-D3 `package:` só testado em `layout` | Entrega 3, junto de 2.6-D2: um caso em variante e um em breakpoint, com o caminho JSON esperado. |

<!-- moved from docs/desenho-tecnico-ui-temas.md: 3a aprovada em 3.2 -->

### Entrega 3.1 Relato: 3a, host Qt, ações móveis e Clássico (codador, 2026-11-19; `dc850d1^..30ace9a`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue ao revisor na branch `ui/temas-v1`, um commit por item: 1 `dc850d1` (2.6-D2 e D3), 2 `9ba1dc8` e `30ace9a` (registro e log dos comandos sem operação), 3 `6dde8a5`, 4 `7ed40c4`, 5 `0df51af`, 6 `69905d8`. 3b não foi tocada. |
| Harnesses | `theme-manifest-harness`: 71 asserções (eram 45). `qt-library-harness`: 9 casos / 356 asserções (Qt 6.4.2, rodou; eram 8 / 156), com o arquivo novo `theme.cpp` (registro, `BuildHost`, a demonstração da seção 1 por JSON, falha que conserva a janela, imagens e ícones). |
| Mutações | Todas derrubam por asserção, com controle limpo: item 1 (4: sem `[`, sem `<!DOCTYPE`, mensagem de SVG, `package:` em variante e em breakpoint); item 2 (4 + 2); item 3 (8); item 4 (7); item 5 (8, no `theme-manifest-harness`); item 6 (4 + `listed_dir`). **Sobrevive:** `setDecideFormatFromContent(false)` em `image.cpp`, redundante com o formato passado ao construtor do `QImageReader` (a mutação sem os dois cai). **Derruba por SIGSEGV, não por asserção:** tirar o `setParent` do campo de busca em `theme_host.cpp` (o campo é apagado com a composição velha). **Sem mutação:** o código novo de `main_window.cpp` (`InitializeTheme`, `ApplyTheme`, `OnReloadTheme`, `LibrarySurface`), que o harness não compila. |
| msvc-check | `origin/ui/temas-v1` a `HEAD`: 20 arquivos, 5 verificados, 15 não verificados (Qt, `nlohmann/json`), 0 achados. |
| Não compilou na nuvem | Build MSVC; `main_window.cpp`, `choice.cpp`, os arquivos Qt de `theme/` no `msvc-check`; o `themes.qrc` (o `rcc` do CMake). |
| Só o Windows confirma | Build MSVC; Clássico no lugar da janela atual (árvore, grade e carrossel pelo modo salvo); View > Recarregar tema; pacote em `themes/` sob o diretório de configuração; ocultar e mostrar a superfície inteira em janela única e ao iniciar o jogo; o menu de modo da lista com o host aplicado; o log "listed at ... root ...". |
| Comandos sem operação | `filter-favorites`, `sort-title` e `sort-playtime` resolvem para uma ação desabilitada, com uma linha de log por camada que os usa. `open-file` e `settings` ligam às ações da janela; `play`, `properties` e `add-directory` à `GameList`. |
| Lacunas locais decididas | `view: list` não tem vista plana de texto: usa a grade, com nota no log. A variante da biblioteca do Clássico sai do modo salvo da lista enquanto a escolha não traz variante (`ChoiceForMode`); o menu de modo reaplica o tema, então um tema de vista fixa passa por cima do menu. Largura de camada e breakpoints resolvem uma vez na aplicação, com a largura do widget central (sem nova resolução ao redimensionar). `SetCollectionView` troca a vista sem gravar `game_list_mode`. `details`, `text`, `image` e `hints` não montam nada e dão uma nota por camada. Estilos de cor, fonte, raio e densidade do pacote não são aplicados (fora do recorte 3a); só os ícones dos comandos. A preferência `appearance_choice` existe e é lida; nada a grava ainda (Aparência é a 5). Clássico embutido só; `studio` e `lounge` seguem fixtures do harness. `tools/theme-manifest-harness/fixtures/classic.json` virou `src/yuzu/theme/packages/classic/theme.json` (o QRC e os dois harnesses leem o mesmo arquivo). A fixture `LibraryVisibility` do harness ganhou `LibrarySurface`. |
| Surpresa | O harness Qt agora liga `package.cpp`, `manifest.cpp` e `catalog.cpp`: precisa de `JSON_INCLUDE` (documentado em `tools/README.md`). |
| Parei por | Fim da entrega 3a. Nenhuma lacuna de contrato apareceu que o recorte não cobrisse. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor. Conferi: `theme-manifest-harness` refeito, 71 asserções (verificado); `classic/theme.json` põe a busca sob a árvore, como hoje, com grade e carrossel como variantes (verificado). Discordo de: nada que bloqueie. Decisões locais: aceitas, com três notas. (1) Breakpoints resolvidos uma vez com `ui->centralwidget->width()` em `InitializeTheme`, que pode rodar antes de a janela ter tamanho (hipótese): sem efeito no Clássico, que não tem breakpoint; a resolução ao redimensionar entra na 3b, junto da escala de 150%. (2) A mutação que derruba por SIGSEGV não conta (`AGENTS.md` 6): o caso do campo de busca precisa de asserção (por exemplo, `QPointer` vivo depois da troca), no delta se o revisor pedir, senão na 3b. (3) O código novo de `main_window.cpp` não tem harness: o Windows é o teste dele (`windows-pending.md`).

### Entrega 3.2 Parecer do diff de 3a e de `34cc194` sobre `30ace9a` (revisor, 2026-11-19)

**Veredito:** aprovado (3a e `34cc194`; falta Windows). [B] abertos: nenhum.

- **[D] 3a-D1:** em `tools/qt-library-harness/theme.cpp`, `ExerciseThemeSwap` guarda `search` em ponteiro cru `QWidget*`; sem `setParent(&library)` em `theme_host.cpp` (`ThemeHost::Apply`), o `DeferredDelete` apaga o campo e a linha seguinte cai por SIGSEGV em vez de falhar asserção (verificado; `AGENTS.md` 6). Alternativa: trocar para `QPointer<QWidget>` e `CHECK(search && ...)` na entrega 3b, como o planejador já anotou em 3.1.
- **[D] 3a-D2:** `ThemeHost::Apply` (`src/yuzu/theme/theme_host.cpp`) chama `ui_root->show()` incondicionalmente ao fim da troca (verificado). Se `OnReloadTheme` ou `SetGameListMode` rodar com a superfície oculta (coleção vazia com `game_list_placeholder`, ou emulação em janela única), `ui_root` reaparece ao lado do outro widget em `ui->horizontalLayout` (hipótese). Alternativa: preservar a visibilidade anterior de `HostWidget()` antes de mostrar `ui_root`.
- **[D] 3a-D3:** em `src/yuzu/theme/host.cpp` (`BuildActions`), `button->setIcon(...)` após `button->setDefaultAction(action)` pode ser sobrescrito por `QToolButton::actionEvent` quando `action` emite `ActionChanged` (por exemplo `RetranslateUI` ou mudança de estado) se a `QAction` não tiver ícone (hipótese). Alternativa: tratar a troca de texto/estado na 3b ou reaplicar ícones do tema após `RetranslateUI`.
- **Fora do diff:** `main_window.cpp` (`InitializeTheme`, `ApplyTheme`, `OnReloadTheme`, `LibrarySurface`, `SetGameListMode`) segue sem harness na nuvem e depende da validação no Windows (`windows-pending.md`). `34cc194` (2.5-D1) separa o nome do arquivo no último `/` ou `\` de `raw_path` antes de `sluggify` em `src/yuzu/game/common.h` (`FilterMatches`), com caso em `tools/qt-library-harness/library.cpp` (`ExerciseFilterUsesFileName`): verificado sem ressalvas.

**Rodou:** leitura do diff (`dc850d1^..30ace9a` e `34cc194`), `git diff --check` (0 achados). **Não rodou:** `theme-manifest-harness` (já rodado pelo codador e planejador, 71 asserções), `qt-library-harness` (já rodado pelo codador, 9 casos / 356 asserções no Qt 6.4.2), `msvc-check` (já rodado pelo codador, 0 achados), build MSVC e Windows.

### Entrega 3.4 Relato: delta 3.3, visibilidade na troca e `QPointer` (codador, 2026-11-19; `60ceae3..07f94ba`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue na branch `ui/temas-v1`: 3a-D2 `60ceae3`, 3a-D1 `07f94ba`. 3a-D3 e a 3b não foram tocadas. |
| Harnesses | `qt-library-harness`: 9 casos / 381 asserções (Qt 6.4.2; eram 356). `theme-manifest-harness`: 71 asserções, sem mudança. |
| Mutações | Todas caem por asserção, controle limpo: `ui_root->show()` incondicional (`HostWidget()->isHidden()`); sem `library.show()` na troca (a lista ficava oculta ao mostrar a superfície); sem o `setParent` do campo de busca (agora `CHECK(search && edit)`, antes SIGSEGV). |
| msvc-check | `e54cc0c..HEAD`: 1 arquivo, 0 verificados (Qt), 0 achados. |
| Só o Windows confirma | Recarregar tema e menu de modo com o jogo em janela única e com o placeholder visível: a biblioteca não reaparece. |
| Lacunas locais decididas | A visibilidade é a marca explícita de ocultar (`isHidden`) de `HostWidget()` antes da troca. Na primeira troca a lista, que podia estar oculta por si, é marcada como mostrada e o estado passa à raiz da superfície; sem isso, mostrar a superfície depois não mostraria a lista (caso do teste). |
| Parei por | Fim do delta. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor. Conferi: `HostWidget()->isHidden()` lido antes da troca e `ui_root->setVisible(!was_hidden)` no lugar do `show()` incondicional (verificado, `theme_host.cpp`). Discordo de: nada. Decisões locais: aceitas.

### Entrega 3.6 Parecer do delta 3.3 sobre `07f94ba` (revisor, 2026-11-19)

**Veredito:** aprovado (delta de `3a-D1` e `3a-D2`; falta Windows para `3a-D2`). [B] abertos: nenhum.

- **Fora do diff:** nada. `60ceae3` lê `HostWidget()->isHidden()` antes da troca, garante `library.show()` e aplica `ui_root->setVisible(!was_hidden)` em `src/yuzu/theme/theme_host.cpp` (`ThemeHost::Apply`), com `ExerciseThemeVisibility` em `tools/qt-library-harness/theme.cpp` (verificado). `07f94ba` guarda `search` e `edit` em `QPointer` e afirma `CHECK(search && edit)` antes de ler `isVisible()` em `ExerciseThemeSwap` (verificado).

**Rodou:** leitura do diff (`60ceae3..07f94ba`), `git diff --check` (0 achados). **Não rodou:** `qt-library-harness` (já rodado pelo codador, 9 casos / 381 asserções no Qt 6.4.2), `theme-manifest-harness` (71 asserções), `msvc-check` (já rodado pelo codador, 0 achados), build MSVC e janela única no Windows.

<!-- moved from docs/desenho-tecnico-ui-temas.md: fechamento 3.3, aplicado e aprovado em 3.6 -->

### Entrega 3.3 Fechamento do parecer 3.2 (planejador, 2026-11-19)

3a aprovada; falta o Windows. As três deixas conferidas no código (verificado).

| Deixa | Decisão e motivo |
| --- | --- |
| 3a-D2 `ui_root->show()` sem condição em `ThemeHost::Apply` | Delta agora, antes do build do Windows. Procede: com o jogo em janela única, Exibir > Recarregar tema e o menu de modo (`ApplyTheme(false)`) continuam acessíveis e poriam a biblioteca sobre o jogo (verificado, `main_window.cpp`: a superfície é escondida ao iniciar o jogo e o menu não é desabilitado). A troca preserva a visibilidade que `HostWidget()` tinha antes; a primeira aplicação segue a regra de hoje (placeholder ou biblioteca). Teste no `qt-library-harness`: superfície oculta, trocar o tema duas vezes, continua oculta; visível continua visível. |
| 3a-D1 ponteiro cru no caso da busca | No mesmo delta (é o mesmo harness): `QPointer` e asserção, para a mutação do `setParent` cair por asserção. |
| 3a-D3 ícone do tema sobrescrito por `ActionChanged` | 3b, junto da tradução: reaplicar os ícones do tema depois de `RetranslateUI` e de mudança de estado da ação, com caso que emite `changed()`. |

<!-- moved from docs/desenho-tecnico-ui-temas.md: 3b aprovada em 3.8 -->

### Entrega 3.0 Recorte da entrega 3 (planejador, 2026-11-19)

**Portão.** A entrega 1 tem o ID do alvo verificado na fronteira de `BootGame` em todas as vistas (harness, relato 1.1); o Windows confirma só o efeito no loader. A 3 começa sem esperar: o host não muda o transporte do ID, e o que derrubaria a decisão é o Windows mostrar outro programa no boot.

**3a (agora), um commit por item:**
1. 2.6-D2 e 2.6-D3 (2.7, no registro).
2. Registro fechado de comandos (`src/yuzu/theme/`): ID do formato → `QAction` da janela ou ação persistente de `GameList`, ligada uma vez, índice fonte resolvido na execução (4). Comando sem operação existente (`filter-favorites`, `sort-*`, se for o caso) fica desabilitado, com uma linha de log por pacote, e é listado no relato; entra na 4.
3. `BuildHost` (4): `row`, `column`, `stack`, `actions` nas três apresentações, `libraryHost`, `collection` com as vistas existentes e `search`. `details`, `text`, `image` e `hints` são da 4: não montam nada e dão uma linha de log por pacote.
4. Troca atômica em `MainWindow` (4): construir oculto, encaixar o mesmo `GameList`, `deleteLater` da árvore antiga, restaurar o cursor; erro conserva a janela anterior e mostra o caminho JSON.
5. Clássico como dado no QRC, reproduzindo a janela atual; `DiscoverPackages` nos dados do usuário (7). Escolha: preferência `ThemeChoice` versionada só com o padrão `classic` e sem migração (a migração e Aparência são a 5), mais "Recarregar tema" no menu Exibir.
6. Recursos só pelo mapa de 2.3-D2; leitura com formato fixo (2.3-D6); log da pasta listada e da raiz resolvida por pacote (2.3-D5).

**Testes da 3a** (`qt-library-harness`, cada um com mutação): a demonstração da seção 1 por JSON (ações em coluna, botões em menu, busca sob a grade, grade → carrossel); clique, atalho e menu acionam o comando uma vez; `PopulateAsync` sem incremento; nenhum widget órfão nem conexão repetida depois de duas trocas; foco e seleção mantidos; pacote inválido conserva a janela.

**3b (depois da revisão da 3a):** `ControllerNavigation` para o controle focado, prévia e Cancelar, escala de 150% e tradução (8, linha 3).

**3b também leva o estilo de widgets** (usuário, 2026-11-19, referência: o visual Chicago95, tipo Windows 95). `ui.style` ganha `widgetStyle`, enumeração fechada `native` (padrão, o de hoje), `fusion` e `windows`, os estilos que o Qt traz em todas as plataformas (`QStyleFactory`); o `windows` desenha bevels, menus, barras de rolagem e cabeçalhos clássicos. E `fontAntialias` (booleano, padrão verdadeiro) para fonte bitmap. Aplicação em `UpdateUITheme`: estilo da aplicação inteira, depois a paleta de novo, porque trocar o estilo a recompõe; os tons do bevel (`light`, `midlight`, `dark`, `shadow` da `QPalette`) saem de `surface`, sem campo novo. Estilo que o Qt do build não tem é erro de pacote, com caminho JSON e log, e a camada fica no anterior. Teste: pacote com `widgetStyle: windows`, `surface` `#C0C0C0`, `accent` `#000080` e `radius` 0, alternado com Clássico duas vezes; menus, diálogos e a árvore trocam de estilo, a paleta é a do pacote e nada sobra do anterior.

### Entrega 3.5 Recorte da 3b: estilo (planejador, 2026-11-19)

A 3b do recorte 3.0 é grande; divide-se. **3b agora, estilo; 3c depois:** controle (`ControllerNavigation`), prévia e Cancelar, escala de 150% e tradução. Um commit por item:

1. Estilo da seção 10, "Estilo": `surface`, `text`, `accent`, `focus`, `surfaceAlt`, `border`, `textMuted`, `radius`, `scrim`, `density` e `font` resolvidos uma vez para `QPalette` e QSS parametrizado em `UpdateUITheme`, escopo local para a biblioteca; luminância decide claro ou escuro (inclusive a barra de título do Windows); o Clássico conserva as folhas QSS de hoje. Fonte local só pelo mapa de recursos.
2. `widgetStyle` (`native`, `fusion`, `windows`) e `fontAntialias` (3.0, "3b também leva"); paleta reaplicada depois de trocar o estilo.
3. Cores com alfa e `background` (4.0c, item 2); `frame` de 9 fatias nos widgets por `border-image` (4.0d, item 1, a parte de widgets).
4. IDs públicos dos indicadores da barra de status e `statusChips` (4.0c, item 3).
5. Breakpoints resolvidos de novo quando a largura cruza um limite (não a cada pixel), preservando seleção e foco (3.1, nota 1 da leitura, no registro).
6. 3a-D3 (3.3, no registro).

Cada campo novo entra no leitor, no schema e no `theme-manifest-harness` no mesmo commit. Testes no `qt-library-harness`, com mutação: pacote claro e escuro de ID arbitrário trocados duas vezes sem estilo residual; `windows` e volta ao `native`; chip com a cor do pacote; breakpoint que muda ao estreitar e volta ao alargar sem perder a seleção; ícone que sobrevive a `changed()`.

### Entrega 3.7 Relato: 3b, o estilo (codador, 2026-11-19; `dc0b63c..8282b5a`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue ao revisor na branch `ui/temas-v1`, um commit por item: 1 `dc0b63c`, 2 `2aed254`, 3 `644844e`, 4 `a618a5a`, 5 `bc3465f`, 6 `8282b5a`. A 3c (controle, prévia, 150%, tradução) não foi tocada. |
| Harnesses | `theme-manifest-harness`: 129 asserções (eram 71) e `schema_check.py` (22 casos, novo, chamado pelo `run.sh`; sem `jsonschema` ele diz que não conferiu). `qt-library-harness`: 9 casos / 609 asserções (Qt 6.4.2; eram 381). |
| Mutações | Item 1: 8, 7 caem; **sobrevive** `ApplyLibrary` sem limpar a folha da raiz, porque a raiz é refeita a cada troca (defesa redundante). Item 2: 6 + 3 sem Qt; uma sobrevivia (voltar ao estilo original) e o caso `windows` direto ao Clássico a derrubou. Item 3: 5 + 7 sem Qt, todas caem; a de `package:` sem prefixo cai por **abort** (exceção não tratada), não por asserção. Item 4: 2 + 3, todas caem. Item 5: 5; duas sobreviviam (restaurar foco; roubar foco) e os casos do campo de busca e de foco ausente as derrubaram. Item 6: 1. Esquema: tirar a regra que proíbe os campos de UI na biblioteca derruba o `schema_check`. |
| msvc-check | `origin/ui/temas-v1` a `HEAD`: 13 arquivos, 5 verificados, 8 não verificados (Qt, `nlohmann/json`), 0 achados. |
| Não compilou na nuvem | Build MSVC; o código novo de `main_window.cpp` (`StyleApplier` no `InitializeTheme`, `SetBaseStyleSheet` no `UpdateUITheme`, a chamada da barra de título, as seis marcas `statusChip`), sem harness e sem mutação. |
| Só o Windows confirma | Build MSVC; barra de título clara e escura pela luminância; Clássico sem mudança visível (folhas QSS de hoje); um pacote claro e um escuro alternados sem resíduo na janela, nos diálogos e no menu; `windows` e volta ao nativo; fundo, moldura e indicadores com a cor do pacote; breakpoints ao arrastar a janela. |
| Lacunas locais decididas | O estilo da UI vale para a aplicação (paleta e QSS gerado depois da folha do arquivo); o da biblioteca, só para a raiz da sua composição (paleta, fonte e QSS). `density` mexe só no padding do QSS (2, 4, 8 px). `focus` e `scrim` são resolvidos e ainda não pintados (delegates da 4). A paleta original é a de quando o `StyleApplier` nasce: uma troca de tema Qt em execução não a atualiza. Fonte de família que não existe não gera diagnóstico (o Qt aceita o nome); fonte local só pelo mapa. `frame` vale para `QMenu`, `QPushButton`, `QToolButton` e `QToolTip`, só em `style` (por nó fica para a 4). O fundo é pintado no widget central; aparece onde as superfícies são translúcidas. Os indicadores levam a propriedade `statusChip`; o nome de objeto `TogglableStatusBarButton` e os QSS de hoje ficam. A largura dos breakpoints é a do widget central; uma falha na reconstrução por largura vai ao log e ao sinal `ResizeApplyFailed`, sem diálogo (um arrasto o repetiria). Mudança em relação à 3a: o foco volta pelo laço de eventos, ao widget que o tinha, e a troca não o toma quando a biblioteca não o tinha. |
| Surpresa | `QApplication::style()` é o proxy da folha de estilo (sem nome) assim que há QSS; o nome do estilo base é lido com a folha levantada por um instante e guardado no `StyleApplier`. Reparentar o widget em foco o deixa oculto até o laço de eventos, por isso o foco restaurado na hora não pegava. |
| Parei por | Fim da 3b. Nenhuma lacuna de contrato apareceu. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor. Conferi: `theme-manifest-harness` refeito, 129 asserções e `schema_check` 22 casos (verificado); em `UpdateUITheme`, `setStyleSheet({})` no lugar de `setStyleSheet(ts.readAll())` não muda nada, porque o segundo `readAll()` já devolvia vazio (verificado, diff de `main_window.cpp`). Discordo de: nada que bloqueie. Notas ao revisor: (1) a mutação de `package:` que cai por abort não conta (`AGENTS.md` 6), e uma exceção não tratada no caminho de carga é o que 4.0e proíbe: conferir se só a mutação a lança. (2) A paleta original guardada no nascimento do `StyleApplier` (hipótese): trocar o tema Qt de hoje (claro e escuro em Configurações) com um pacote de cor ativo, ou depois de voltar ao Clássico, pode deixar a paleta antiga. (3) O código novo de `main_window.cpp` só o Windows testa.

### Entrega 3.8 Parecer do diff da 3b (estilo) sobre `8282b5a` (revisor, 2026-11-19)

**Veredito:** aprovado (falta Windows). [B] abertos: nenhum.

- **[D] 3b-D1:** `StyleApplier` (`src/yuzu/theme/style_apply.cpp`, `StyleApplier::StyleApplier` e `SetBaseStyleSheet`) guarda `original_palette` na construção e não a atualiza quando `MainWindow::UpdateUITheme` troca o tema Qt em Configurações; se o usuário mudar o tema Qt com um pacote ativo ou antes de voltar ao Clássico, a restauração volta à paleta inicial (verificado no código; entra na entrega 5). Alternativa: atualizar `original_palette` ao trocar a paleta base em `UpdateUITheme`.
- **[D] 3b-D2:** `StyleApplier::MakeStyleSheet` e `LoadFont` (`src/yuzu/theme/style_apply.cpp`) convertem `std::filesystem::path` com `generic_string()` e `string()`, o que no Windows pode falhar em caminhos fora da página de código ANSI (hipótese). Alternativa: usar `QString::fromStdU16String(path.u16string())` (e barras `/` para `url(...)`).
- **[D] 3b-D3:** em `PackageRef` (`src/yuzu/theme/manifest.cpp`), `Require(text.starts_with("package:") && text.size() > 8, ...)` garante o tamanho antes de `text.substr(8)`, então só a mutação que tira o `Require` lança `std::out_of_range` e cai por abort em vez de asserção (verificado; `AGENTS.md` 6). Alternativa: na mutação, testar também `"local/bg.png"` (> 8 bytes) para o erro ser capturado por asserção.
- **Fora do diff:** `main_window.cpp` (`StyleApplier` em `InitializeTheme`, `SetBaseStyleSheet` em `UpdateUITheme`, barra de título e `statusChip`) segue sem harness na nuvem e aguarda o Windows (`windows-pending.md`).

**Rodou:** leitura do diff (`dc0b63c^..8282b5a`), `git diff --check` (0 achados). **Não rodou:** `theme-manifest-harness` (já rodado pelo codador e planejador, 129 asserções e `schema_check.py` 22 casos), `qt-library-harness` (já rodado pelo codador, 9 casos / 609 asserções no Qt 6.4.2), `msvc-check` (já rodado pelo codador, 0 achados), build MSVC e Windows.

<!-- moved from docs/desenho-tecnico-ui-temas.md: delta 3.9 aprovado em 3.12 -->

### Entrega 3.9 Fechamento do parecer 3.8 e o que vem (planejador, 2026-11-19)

3a e 3b aprovadas; falta o Windows. Deixas conferidas no código (verificado):

| Deixa | Decisão e motivo |
| --- | --- |
| 3b-D2 caminho por `string()` | Delta agora, antes do build do Windows. Procede e é maior: `QString::fromStdString(path.string())` em `image.cpp` (ícones, desde a 3a) e `generic_string()` e `string()` em `style_apply.cpp` (moldura e fonte). No Windows, `string()` sai na página de código ANSI e `fromStdString` lê UTF-8: um perfil `C:\Users\João` quebra todo recurso de `themes/`. Converter sempre por `u16string()` (e `/` em `url(...)`); caso no `qt-library-harness` com pasta de pacote de nome não ASCII, e a mutação que volta a `string()`. Procurar o mesmo padrão no resto de `src/yuzu/theme/` e em `library_metadata.cpp`. |
| 3b-D1 paleta original presa | No mesmo delta (cabe em poucas linhas): `UpdateUITheme` atualiza a paleta e a fonte base do `StyleApplier` antes de reaplicar o pacote; caso que troca a paleta base com pacote ativo e volta ao Clássico. |
| 3b-D3 mutação que cai por abort | No mesmo delta: o caso de `package:` também com texto maior que 8 bytes sem o prefixo, para a mutação cair por asserção. |

**3c, depois do delta:** `ControllerNavigation` para o controle focado e a tabela de entrada da seção 10; prévia e Cancelar (4, "Troca atômica"); escala de 150%; tradução. Recorte quando o delta voltar.

### Entrega 3.10 Relato: delta 3.9, caminhos em UTF-8, paleta base e mutação por asserção (codador, 2026-11-19; `d8224f5..6444282`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue na branch `ui/temas-v1`, um commit por item: 3b-D2 `d8224f5`, 3b-D1 `de44d67`, 3b-D3 `6444282`. A 3c não foi tocada. |
| Harnesses | `theme-manifest-harness`: 141 asserções (eram 129), `schema_check` 22 casos e o novo `path_lint.py`. `qt-library-harness`: 9 casos / 660 asserções (Qt 6.4.2; eram 609). |
| Mutações | Rebase (4): sem recapturar paleta e fonte, sem a folha, sem reaplicar o pacote, e `Restore` sem a paleta caem por asserção. `package:` por tamanho em vez de conteúdo cai por asserção (3b-D3). Voltar a `string()` ou `generic_string()` cai no `path_lint.py` (em `image.cpp`, `package.cpp` e `style_apply.cpp`). **Não cai por teste de comportamento no Linux:** voltar a `string()`, porque aqui `string()` já é UTF-8; só o Windows (página de código ANSI) distingue. Por isso a guarda é o lint sobre o código, mais os casos de pasta e arquivos com nome não ASCII (`João-ç`, `ícone.png`, `fôrma.ttf`, `céu.png`, `cantó.png`) nos dois harnesses. **Sobrevive e foi removido:** a releitura do nome do estilo base no `Rebase`, redundante porque `Restore` já o repõe. |
| msvc-check | `431bbaf..HEAD`: 7 arquivos, 2 verificados, 5 não verificados (Qt), 0 achados. |
| Não compilou na nuvem | Build MSVC; `UpdateUITheme` com `Restore` e `Rebase` em `main_window.cpp` (sem harness). |
| Só o Windows confirma | Um perfil com acento (`C:\Users\João`) carregando ícone, fundo, moldura e fonte de `themes/`; trocar o tema Qt do aplicativo com um pacote ativo e voltar ao Clássico. |
| Lacunas locais decididas | `PathFromUtf8`, `Utf8FromPath` (`path_util.h`) e `QStringFromPath` (`image.h`) são os únicos caminhos de conversão; a extensão e o rótulo do pacote passam por eles. `library_metadata.cpp` não tinha o padrão (já usa `PathToUTF8String`). `Restore` e `Rebase` são públicos no `StyleApplier`; o `UpdateUITheme` chama `Restore` no início e `Rebase` no fim, depois da barra de título (o `Rebase` reaplica o pacote e a avisa de novo). |
| Parei por | Fim do delta. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor. Conferi: nenhum `fromStdString(...string())` sobra em `src/yuzu/theme/` e `src/qt_common/game_list/` (verificado, `grep`); `theme-manifest-harness` refeito, 141 asserções, `schema_check` 22 casos e `path_lint` 23 arquivos limpos (verificado). Discordo de: nada. Decisões locais: aceitas; o lint como guarda do que o Linux não distingue está bem declarado.

### Entrega 3.12 Parecer do delta 3.9 sobre `6444282` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. 3b-D1, 3b-D2 e 3b-D3 fechados no código; falta o Windows.

- **Nota de faixa:** o pedido diz `d8224f5..6444282`, que exclui `d8224f5` (3b-D2, caminhos em UTF-8); a faixa só tem `de44d67` e `6444282`. Revisei `d8224f5^..6444282`.
- **[D] 3.12-D1:** `StyleApplier::Restore` troca paleta e fonte do aplicativo mesmo sem pacote ativo, e `UpdateUITheme` o chama sempre. Em `__unix__`, `MainWindow::changeEvent` chama `UpdateUITheme` num `PaletteChange` do sistema: `Restore` repõe a paleta antiga de forma explícita (o evento volta sem recursão, pela guarda de `last_window_color`) e `Rebase` grava essa paleta velha como original. O tema escuro do sistema perde a paleta nova e deixa de acompanhá-la (hipótese, só leitura; sem Qt aqui e fora do alvo Windows). No Windows o único retoque de paleta em `UpdateUITheme` é `AdjustLinkColor`, que o ciclo preserva. Alternativa: `Restore` e `Rebase` só atuam com `ui_style` ativo, o que devolve o caminho sem pacote ao comportamento anterior.
- **[D] 3.12-D2:** `path_lint.py` só vê `.string()`, `.generic_string()` e `.native()`. `canonical_root / std::string` e `std::filesystem::path(std::string)` compilam e usam a página ANSI no Windows, e nada impede a volta do padrão que o `d8224f5` removeu à mão (verificado: nenhum sobra hoje, `grep` de operandos de `/` e de construtores). Alternativa: o lint recusar `path` construído ou concatenado com operando que não seja literal nem `PathFromUtf8`. `QStringFromPath` usa `u16string()`, que no libstdc++ pode lançar com nome de arquivo em UTF-8 inválido (hipótese; só Linux).
- **[D] 3.12-D3:** `SetBaseStyleSheet` ficou sem chamador de produção (só o harness o usa), e `Restore` repete o corpo de `ApplyUi(nullopt)` sem o aviso à barra de título. Cada troca de tema agora reaplica a folha do aplicativo três vezes (`Restore`, `UpdateUITheme`, `Rebase`); é só ação do usuário e não foi medido (hipótese). Alternativa: `Restore` não gravar a folha, já que o chamador a grava, e `ApplyUi` reaproveitar `Restore`.
- **Fora do diff:** nada.

**Pontos conferidos.** 3b-D2: `PathFromUtf8`, `Utf8FromPath` e `QStringFromPath` cobrem `package.cpp`, `image.cpp`, `style_apply.cpp` e o rótulo do pacote; `main_window.cpp` já usava `PathToUTF8String` (verificado). Os casos de nome não ASCII usam pasta, ícone, fonte e fundo e conferem o caminho canônico no mapa. Como o Linux não distingue `string()`, a guarda é o lint, como o relato declara. 3b-D1: `Restore` antes e `Rebase` depois da barra de título, que o `Rebase` reaplica via `ApplyUi`; o teste cobre paleta, fonte e folha, com as 4 mutações do relato. 3b-D3: minha mutação (só `text.size() > 8`, sem `starts_with`) sai com código 1 por asserção em `$.ui.style.background.image`, não por abort.

**Rodou:** `theme-manifest-harness` 141 asserções, `schema_check` 22 casos, `path_lint` 23 arquivos limpos (`nlohmann/json` 3.11.3); 1 mutação própria. **Não rodou:** `qt-library-harness` (sem Qt6 aqui; relato 9 casos / 660 asserções), as 4 mutações do `Rebase` (relato), `msvc-check`, `UpdateUITheme` com `Restore` e `Rebase` (sem harness) e o build MSVC com perfil acentuado (Windows).

<!-- moved from docs/desenho-tecnico-ui-temas.md: recorte da 3c, implementado (relato 3.13) -->

### Entrega 3.11 Recorte da 3c (planejador, 2026-11-19)

Um commit por item; contrato em 4 e em 10 ("Entrada e movimento", "Cursor e custo de aplicação").

1. **Controle:** a conexão de `ControllerNavigation` encaminha ao widget focado (não mais sempre à vista corrente), respeitando janela modal, captura do jogo e configuração de botões. Tabela de 10: direcional navega; A/B confirmam e voltam (foco ao acionador); X abre a busca; Y, o menu de contexto com Propriedades; L/R, região de foco anterior e seguinte (ordem do layout); −, filtros e variantes; +, menu com Configurações e Voltar à biblioteca. Repetição só de navegação e ajuste: primeiro passo imediato, 350 ms, depois 90 ms; para ao soltar, perder o foco ou o jogo pegar a entrada. Joy-Con avulsos e os sticks do handheld pelo controller deles.
2. **Prévia e Cancelar** no `ThemeHost`: o mesmo fluxo da troca atômica, em memória, com cópia do cursor e da escolha anterior; Cancelar restaura as duas; Aplicar persiste as duas camadas juntas. A tela que chama é a 5; aqui, a API e os testes.
3. **150%:** breakpoints, `minSize` futuro e molduras em pixels lógicos; o harness roda os casos de troca, breakpoint e moldura com `QT_SCALE_FACTOR=1.5`.
4. **Tradução:** rótulos e nomes acessíveis dos comandos vêm das `QAction` traduzidas; `RetranslateUI` reaplica o tema sem reconstruir a coleção; menu de ações com nome acessível.

Fica para a 3d: teclado na tela da busca pelo controle e o retorno ao frontend durante o jogo (10). Testes no `qt-library-harness`, com mutação: evento de controle chega ao widget focado e não à vista com um diálogo modal aberto; repetição com os tempos certos e parada ao soltar; L/R percorre as regiões na ordem; prévia → Cancelar restaura escolha, cursor e estilo; a 150% o breakpoint muda na mesma largura lógica; trocar o idioma mantém os ícones e a seleção.

<!-- moved from docs/desenho-tecnico-ui-temas.md: relato da 3c, revisado em 3.15 -->

### Entrega 3.13 Relato: 3c, controle, prévia, 150% e tradução (codador, 2026-11-19; `9fe7945..6bd857b`)

| Campo | Resultado |
| --- | --- |
| Estado | Entregue ao revisor na branch `ui/temas-v1`, um commit por item: 1 `9fe7945`, 2 `e77d8f5`, 3 `de26b9f`, 4 `6bd857b`. A 3d (teclado na tela e retorno durante o jogo) não foi tocada. |
| Harnesses | `qt-library-harness`: 9 casos / 785 asserções a 100% e 799 a 150% (`QT_SCALE_FACTOR=1.5`, segunda execução do `run.sh`; Qt 6.4.2; eram 660). `theme-manifest-harness`: 141, sem mudança. |
| Mutações | Item 1: 8 + 3 (repetição de 350 ms e 90 ms, modal, captura, jogo, soltar, B com foco, L e R); duas sobreviviam porque o teste usava as próprias constantes, e os tempos escritos no teste as derrubaram. Item 2: 5, todas caem. Item 3: 3 (fundo sem DPR, corte da moldura em pixel de dispositivo, largura em pixels de dispositivo), todas caem a 150%. Item 4: 5 + 1; o código do tooltip era redundante (o `QToolButton` já o acompanha) e saiu; a junção de vários eventos de idioma ganhou caso. |
| msvc-check | `origin/ui/temas-v1` a `HEAD`: 15 arquivos, 0 verificados (Qt), 0 achados. |
| Não compilou na nuvem | Build MSVC; `ControllerNavigation` real (HID: o mapeamento por estilo de controle e o sinal `PadButtonChanged` entre threads), `main_window.cpp` (ligação do roteador e de `Committed`) e `configure_input_player.cpp` (a propriedade `capturesController`), sem harness. |
| Só o Windows confirma | Controle real: A, B, direcional, sticks do handheld, L e R, X, Y, − e +, Joy-Con esquerdo e direito avulsos; diálogo de mapeamento de botões que segura o controle; repetição no jogo parado e parada ao iniciar o jogo; idioma trocado em execução; 150% de verdade. |
| Lacunas locais decididas | Roteador: o alvo é o menu aberto, o diálogo modal (seu foco) ou o widget focado da janela, e a vista da coleção sem foco; o aplicativo em segundo plano não recebe nada. "Captura do jogo" é `emulation_running`; "configuração de botões" é a propriedade `capturesController`, ligada pelo `ConfigureInputPlayer` enquanto espera um botão. A confirma clicando num botão e manda Enter ao resto. X só foca a busca (o teclado na tela é da 3d). Y abre o menu de contexto da entrada atual, com Propriedades. − abre um menu com as variantes da biblioteca e os comandos de filtro e ordem (ainda desabilitados). + abre um menu só com Configurações: não há painel rápido nem "Voltar à biblioteca" (3d). As regiões de L e R são os botões de ação, a vista visível e a busca, em ordem de layout. `ControllerNavigation` ganhou `PadButtonChanged`; `TriggerKeyboardEvent` segue para os diálogos que o usam, e a `GameList` deixou de usá-lo. O handheld passa a ler os próprios sticks (antes lia os do jogador 1 duas vezes), o que também vale para o sinal antigo. Prévia: `Preview`, `Cancel` e `Commit` no `ThemeHost`; `Committed` leva as duas camadas e a janela grava `appearance_choice`; a tela que chama é a 5. A tradução é um filtro de `LanguageChange` na janela que reaplica o tema uma vez, no laço de eventos (sem passar pelo `RetranslateUI` da janela). |
| Parei por | Fim da 3c. Nenhuma lacuna de contrato apareceu. |

**Leitura do planejador (2026-11-19).** Veredito: segue ao revisor. Conferi: o roteador liga-se a `ControllerNavigation::PadButtonChanged` por conexão automática (`main_window.cpp`, `InitializeTheme`), que vira enfileirada se o sinal vier de outra thread (verificado, leitura). Discordo de: nada que bloqueie. Notas ao revisor: (1) a leitura dos sticks do handheld mudou também para o sinal antigo (antes lia os do jogador 1 duas vezes): é correção fora dos temas, num caminho que todo usuário de controle usa; (2) `PadButton` atravessando threads precisa de tipo registrado para a conexão enfileirada (hipótese: o Qt 6 registra no `connect` por ponteiro de função); (3) a `GameList` deixou `TriggerKeyboardEvent`: com o Clássico, o controle na biblioteca precisa se comportar como antes (Windows).

<!-- moved from docs/desenho-tecnico-ui-temas.md: 3c-B1 e 3.12 fechados em 3.18 -->

### Entrega 3.14 Fechamento do parecer 3.12 (planejador, 2026-11-19)

Delta 3.9 aprovado; falta o Windows. **Retirada:** a faixa do pedido ao revisor (`d8224f5..6444282`) excluía `d8224f5`; o certo era `d8224f5^..6444282`, que o revisor usou. Deixas conferidas no código (verificado), num delta depois da 3c, para não cruzar com ela:

| Deixa | Decisão e motivo |
| --- | --- |
| 3.12-D1 `Restore` e `Rebase` sem pacote ativo | Delta. Sem `ui_style` ativo, os dois não fazem nada: o caminho sem pacote volta a ser o de antes da 3b, e o Clássico não paga nada. Não afeta o Windows (no Windows só `AdjustLinkColor` mexe na paleta, e o ciclo a preserva), por isso não segura o build. |
| 3.12-D3 folha aplicada três vezes | No mesmo commit de D1: `Restore` não grava a folha (o chamador grava), `ApplyUi(nullopt)` reaproveita `Restore`, e `SetBaseStyleSheet` sem chamador de produção sai ou passa a ser o único caminho. |
| 3.12-D2 lint só vê `.string()` | Delta: `path_lint.py` recusa `path` construído ou concatenado com operando que não seja literal nem `PathFromUtf8`; caso negativo no próprio lint. |

### Entrega 3.15 Parecer do diff da 3c sobre `6bd857b` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B] abertos: `3c-B1`. Prévia/Cancelar/Aplicar, 150% e tradução aprovados.

- **[B] 3c-B1:** `ConfigureInputPlayer::HandleClick` (`src/yuzu/configuration/configure_input_player.cpp`) grava `capturesController` em `this`, que é um `QWidget` filho em `ConfigureInput` / `ConfigureDialog` (`configure_input_player.h`, `configure_input.cpp`), mas `ControllerRouter::Blocked` (`src/yuzu/theme/controller_router.cpp`) só lê `QApplication::activeModalWidget()->property("capturesController")` (que é `ConfigureDialog`, o diálogo modal de topo) (verificado). Durante o mapeamento real de um botão, `Blocked()` devolve falso e o controle continua navegando ou fechando o diálogo. Fecha quando: `ControllerRouter::Blocked` percorrer também os ancestrais do widget focado até o modal (ou `ConfigureInputPlayer` marcar `window()`), com caso no `qt-library-harness` em que um filho do diálogo modal segura `capturesController` e o evento do controle não chega ao foco.
- **[D] 3c-D1:** `ControllerNavigation::ControllerUpdateStick` (`src/yuzu/util/controller_navigation.cpp`) corrigiu `handheld_sticks` para `handheld_controller->GetSticksValues()` também no caminho antigo `TriggerKeyboardEvent`, e `GameList` deixou esse sinal pelo `ControllerRouter` (`src/yuzu/game/game_list.cpp`) (verificado). Muda o caminho antigo de controle e o comportamento no Clássico, que só o Windows com controle real confirma.
- **[D] 3c-D2:** em `MainWindow::InitializeTheme` (`src/yuzu/main_window.cpp`), `env.open_search` chama `game_list->SearchPart()->setFocus(...)`, sem efeito quando a barra de busca está oculta (verificado). Fica para a 3d junto do campo transitório / teclado na tela (`3.11`).
- **Fora do diff:** nada. **Nota 2 (PadButton):** `src/yuzu/theme/pad.h` declara `Q_DECLARE_METATYPE(DesktopTheme::PadButton)` e `ControllerNavigation::ControllerNavigation` (`src/yuzu/util/controller_navigation.cpp`) chama `qRegisterMetaType<DesktopTheme::PadButton>()` antes de registrar os callbacks HID (verificado).

**Rodou:** leitura do diff (`9fe7945^..6bd857b`), `git diff --check` (0 achados). **Não rodou:** `qt-library-harness` (já rodado pelo codador, 9 casos / 785 a 100% e 799 a 150% no Qt 6.4.2), `theme-manifest-harness` (141 asserções), `msvc-check` (já rodado pelo codador, 0 achados), build MSVC e controle real no Windows.

### Entrega 3.17 Fechamento do parecer 3.15 (planejador, 2026-11-19)

Prévia, 150% e tradução aprovados; o controle está bloqueado por 3c-B1. Tudo conferido no código (verificado).

| Item | Decisão e motivo |
| --- | --- |
| 3c-B1 `capturesController` num filho do modal | Aceito, sem contra-evidência: a propriedade é gravada em `ConfigureInputPlayer` (`configure_input_player.cpp`, `HandleClick`) e `ControllerRouter::Blocked` só lê `activeModalWidget()`. Correção geral, não por diálogo: `Blocked` percorre do widget focado até a janela de topo e bloqueia se qualquer um tiver `capturesController`. Caso do parecer no `qt-library-harness` e a mutação que volta a ler só o modal. Entra no delta 3.14, em commit próprio. |
| 3c-D1 sticks do handheld e `GameList` pelo roteador | Fica para o Windows, que já tem o controle real no roteiro; é correção, e só um controle de verdade a confirma. |
| 3c-D2 X sem efeito com a busca oculta | 3d, com o campo transitório e o teclado na tela. |

<!-- moved from docs/desenho-tecnico-ui-temas.md: entrega 3 aprovada em 3.21 -->

### Entrega 3.21 Parecer do delta de 3.14-B1 sobre `ea25835` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum (`3.14-B1` fechado).

- **[D] 3.14-D2:** em `tools/qt-library-harness/theme.cpp` (`ExerciseThemeStyle`), `app_sheet` usa `QTextEdit` e as asserções conferem `root->palette()` e `root->styleSheet()`, sem conferir a vista filha (`GameList::CollectionPart()`, `QTreeView`/`QListView`). Em `src/yuzu/theme/style_apply.cpp` (`MakeStyleSheet`), `QAbstractItemView` já recebe `background`, `alternate-background-color`, `color`, `selection-background-color` e `selection-color`, mas regra mais específica na folha do aplicativo (ex.: `QTreeView`/`QListView`) ou leitor direto de `QPalette::Base`/`Highlight` sob `library_root` não está exercitado no harness (verificado no código; falta Windows para conferir com a folha real). Alternativa: ampliar `ExerciseThemeStyle` com regra de `QAbstractItemView`/`QWidget` em `app_sheet` e asserção na vista filha, ou conferir no Windows com o tema escuro.
- **Fora do diff:** nada.

**Rodou:** leitura do diff (`ea25835^..ea25835`), `git diff --check` (0 achados). **Não rodou:** `qt-library-harness` (sem Qt6 na nuvem; relato 3.20 com 9 casos / 796 a 100% e 810 a 150%, e mutação derrubada), `theme-manifest-harness` (141 asserções), `msvc-check` (relato 3.20 com 0 achados), build MSVC e Windows.

### Entrega 3.20 Relato: delta 3.14-B1, cor da biblioteca com a folha do aplicativo (codador, 2026-11-20; `686a52b..ea25835`)

```text
Item: Temas Qt, delta 3.14-B1. Commits: `686a52b..ea25835` (1 commit). Relato: `desenho-tecnico-ui-temas.md` 8, 3.20.
Harnesses: `qt-library-harness`: 9 casos / 796 (100%) e 810 (150%) asserções, Qt 6.4.2 (iguais a 3.16); `theme-manifest-harness`: 141, `schema_check` 22, `path_lint` 26.
Mutações: 1 de 1 derrubada por asserção (`ApplyLibrary` volta a só paleta: `theme.cpp:699`). Sem a correção o caso já falhava com a folha ligada. Controle 0 de 1.
msvc-check: `686a52b..HEAD`: 1 arquivo, 0 verificados (Qt), 0 achados.
Não compilou na nuvem: `style_apply.cpp` no MSVC.
Só o Windows confirma: a biblioteca com a cor da camada nos temas escuro e claro do aplicativo, com um pacote que tem `library.style`.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (uma regra a mais no QSS da raiz, gerada uma vez por aplicação do tema).
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Reprodução:** com qualquer folha ligada no aplicativo (até `/*base*/`) a paleta da raiz saía da cor da camada; o `SetBase` não limpa mais a folha, e `ExerciseThemeStyle` usa `/*base*/ QTextEdit { background-color: #303030; }` (classe fora do fixture).
- **Correção:** `ApplyLibrary` marca a raiz com a propriedade `vibedenLibraryRoot` e põe no início do QSS dela `*[vibedenLibraryRoot="true"] { background-color; color }` com `surface` e `text`; a paleta fica, para o caso sem folha. Causa (hipótese, pelo efeito): o estilo de folha do Qt refaz a paleta do widget quando a folha dele muda, e a paleta posta antes se perde.

**Leitura do planejador (2026-11-20).** Veredito: segue ao revisor. Conferi: o relato diz que o caso já falhava com a folha ligada e passa com a correção (relato). Discordo de: nada que bloqueie. Nota ao revisor: a regra nova cobre `background-color` e `color` da raiz; a vista da coleção (árvore, grade, carrossel) pinta o fundo com o papel `Base` e a seleção com `Highlight` da paleta. Se a paleta da raiz se perde sob a folha do aplicativo, as vistas filhas também podem ficar com as cores da folha (hipótese). O caso deve conferir a cor da vista visível, não só a da raiz.

### Entrega 3.19 Fechamento do parecer 3.18 (planejador, 2026-11-20)

3c-B1, 3.12-D1 e D2 aprovados. Restam:

| Item | Decisão e motivo |
| --- | --- |
| 3.14-B1 harness limpa a folha do aplicativo | Aceito; é o ponto da leitura de 3.16 (verificado: `SetBase` em `theme.cpp` chama `qApp->setStyleSheet(QString())` depois de `Rebase`, e em produção `UpdateUITheme` liga a folha do arquivo antes de `InitializeTheme`). Delta: o harness mantém a folha ativa (uma folha de teste com cor de fundo própria, como a do tema escuro de hoje); reproduzir; se a paleta da raiz da biblioteca perder para a folha do aplicativo, a camada passa a valer pelo QSS gerado com seletor da raiz da biblioteca (que vence a folha do aplicativo por especificidade), não só pela paleta. Caso: a cor de `library.style.surface` aparece na raiz da biblioteca com a folha do aplicativo ativa, e a mutação que volta a só paleta cai. |
| 3.14-D1 lint só vê o primeiro operando | Fica declarada: nenhum caso hoje; volta se aparecer cadeia de `/` com variável. |

### Entrega 3.18 Parecer do delta de 3c-B1 e 3.14 sobre `510a0f6` (revisor, 2026-11-20)

**Veredito:** bloqueado. [B] abertos: `3.14-B1`. `3c-B1`, `3.12-D1` e `3.12-D2` aprovados.

- **[B] 3.14-B1:** `SetBase` em `tools/qt-library-harness/theme.cpp` limpa `qApp->setStyleSheet(QString())` após `Rebase()`, mascarando o caso de produção (`MainWindow::UpdateUITheme` em `src/yuzu/main_window.cpp` antes de `InitializeTheme`), no qual o próprio relato 3.16 observou que a paleta de `library_root` (`StyleApplier::ApplyLibrary`, `src/yuzu/theme/style_apply.cpp`) saiu da cor de `library.style` quando a folha QSS do aplicativo estava ativa antes do primeiro tema (verificado no relato 3.16 e em `main_window.cpp`; hipótese de causa em `QStyleSheetStyle`, sem Qt6 local para reproduzir). Fecha quando: remover `qApp->setStyleSheet(QString())` de `SetBase` no harness, investigar a divergência de paleta sob QSS ativo no `qApp`, corrigir `StyleApplier::ApplyLibrary` se confirmada no Qt6, e passar `ExerciseThemeStyle` com a folha base ativa.
- **[D] 3.14-D1:** `tools/theme-manifest-harness/path_lint.py` (`JOIN`, `CTOR`) só confere o primeiro operando de `/` e não lê `path nome(x)` (já declarado no relato 3.16) (verificado). Alternativa: ampliar se aparecer cadeia com mais de um `/` ou construção direta por variável.
- **Fora do diff:** nada.

**Rodou:** leitura do diff (`1e63ba2^..510a0f6`), `git diff --check` (0 achados), `python3 -I tools/theme-manifest-harness/path_lint.py` (26 arquivos limpos, auto-teste passou). **Não rodou:** `qt-library-harness` (sem Qt6 na nuvem; relato 3.16 com 9 casos / 796 a 100% e 810 a 150%), `theme-manifest-harness` (141 asserções), `msvc-check` (relato 3.16 com 0 achados), build MSVC e Windows.

### Entrega 3.16 Relato: delta 3.14 e 3c-B1 (codador, 2026-11-20; `f061d5f..510a0f6`)

```text
Item: Temas Qt, delta 3.14 mais 3c-B1. Commits: `f061d5f..510a0f6` (3 commits: B1 `1e63ba2`, D1 com D3 `85fe1f3`, D2 `510a0f6`). Relato: `desenho-tecnico-ui-temas.md` 8, 3.16.
Harnesses: `qt-library-harness`: 9 casos / 796 (100%) e 810 (150%) asserções, Qt 6.4.2 (eram 785 e 799); `theme-manifest-harness`: 141 asserções, `schema_check` 22, `path_lint` 26 arquivos e a prova própria.
Mutações: 3 de 3 derrubadas por asserção (B1: voltar a ler só o modal, `theme.cpp:1215`; D1: tirar o retorno de `Restore` sem pacote, `:1137`; D3: `Restore` voltar a gravar a folha, `:1111`); `path_lint`: `canonical_root / std::string(rel)` em `package.cpp` cai no lint. Controle 0 de 4.
msvc-check: `f061d5f..HEAD`: 3 arquivos, 0 verificados (faltam headers do Qt), 0 achados.
Não compilou na nuvem: `controller_router.cpp`, `style_apply.cpp` e `style_apply.h` no MSVC; `main_window.cpp` (`UpdateUITheme`) não mudou e não tem harness.
Só o Windows confirma: o mapeamento real de um botão no diálogo de entrada (o controle não navega nem fecha); `UpdateUITheme` sem pacote ativo (a cor de link de `AdjustLinkColor` continua); com pacote ativo, o ciclo trocar o tema do aplicativo e voltar.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (a leitura sobe a árvore de pais por botão do controle; o `Rebase` e o `Restore` só rodam na troca de tema do aplicativo).
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **B1:** `Blocked` sobe de `Target()` (menu, foco do modal ou foco da janela) até o topo; o modal entra porque `Target()` cai nele quando não há foco.
- **D1:** `Rebase` sem pacote ainda grava paleta, fonte e folha, sem aplicar nada: sem isso um pacote escolhido depois restauraria o visual do início. O construtor passa a ler a folha do aplicativo (antes `base_sheet` começava vazia e o primeiro `ApplyUi(nullopt)` apagava a folha do arquivo, hipótese não exercida em produção).
- **D3:** `SetBaseStyleSheet` saiu (sem chamador de produção); o harness usa `SetBase`, que grava a folha e chama `Rebase`, e depois a esvazia: com a folha do aplicativo ligada antes do primeiro tema, a paleta da raiz da biblioteca saiu da cor da camada da biblioteca (surpresa, só no fixture; não investigada).
- **D2:** o lint vê construtor `path(x)` e `esquerda / x` (nome com root, dir, path, file ou folder); não vê `path nome(x)` nem `a / "lit" / x`.

**Leitura do planejador (2026-11-20).** Veredito: segue ao revisor. Conferi: o relato cobre os três itens do pedido com mutação por asserção (relato, não refeito). Discordo de: nada que bloqueie. Nota ao revisor: a surpresa de D3 (com a folha do aplicativo ligada antes do primeiro tema, a raiz da biblioteca não ficou com a cor da camada) pode não ser só do fixture: no Windows o tema escuro de hoje já carrega uma folha QSS do aplicativo, e um pacote com `library.style` cairia nesse caso (hipótese). Pedir a reprodução e, se proceder, um [B].

<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3.23 Relato: macros QT_NO_CAST_*, lint de /GR- e C5245, e 3.14-D2 (codador, 2026-11-25; `b52bf89..12e5f52`)

```text
Item: 3.22. Commits: `b52bf89..12e5f52` (3 commits). Relato: `desenho-tecnico-ui-temas.md` 8 (3.23).
Harnesses: `qt-library-harness`: 9 casos / 798 asserções (100%) e 9 casos / 812 asserções (150%), Qt 6.4.2 + `qt_lint`: 262 RTTI / 22 C5245; `theme-manifest-harness`: 141 asserções + `path_lint` 26.
Mutações: 1 de 1 derrubada por asserção (`style_apply.cpp` sem `QAbstractItemView` cai em `theme.cpp:708`); `qt_lint` derruba 4 de 4 negativos no auto-teste e `IsDirection` em `5e72c3f^`.
msvc-check: `msvc-check: 0 file(s): 0 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)`.
Não compilou na nuvem: nenhum (nenhum arquivo de `src/` foi tocado; `QT_NO_CAST_*` só exigiu ajuste nos arquivos do próprio harness).
Só o Windows confirma: build MSVC completo (`main_window.cpp` inteiro).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: `qt_lint.py` separado em `tools/qt-library-harness/` (com auto-teste e registrado em `code-index.md`) em vez de inline no `run.sh`.
Parei por: fim da entrega.
```

- `schema_check.py` pulou a validação do esquema no `theme-manifest-harness` porque `python3` do ambiente (`/opt/pyenv/shims/python3`) não tem `jsonschema`.

**Leitura do planejador (2026-11-25).** Veredito: segue ao revisor. Conferi: 3 commits separados como pedido (`b52bf89..12e5f52`), `qt_lint.py` rodado aqui (262 RTTI / 22 C5245, auto-teste passou), `docs_check.py --check`, `--commits` e `code_index.py --check` com 0 problemas; nenhum arquivo de `src/` precisou de ajuste para `QT_NO_CAST_*` (relato). Discordo de: nada que bloqueie. Nota ao revisor: `qt_lint.py` checa C5245 por regex sobre texto sem comentários/strings nos 4 caminhos fixos do tema/game_list/`main_window.cpp` — conferir se o escopo e o parser não têm ponto cego relevante para o objetivo de lint barato.

### 3.24 Parecer do diff sobre `12e5f52` (revisor, 2026-11-25)

**Veredito:** bloqueado. [B] abertos: `3.22-B1`, `3.22-B2` e `3.22-B3`.

- **[B] 3.22-B1:** o lint deixa passar funções de ligação interna sem uso em arquivos que ele varre.
  `find_unused_internal` (`tools/qt-library-harness/qt_lint.py:106`, :136) só procura `static` na
  profundidade zero e aceita qualquer ocorrência do nome como uso. O próprio
  `AsBackgroundLayer` (`src/yuzu/theme/style_apply.cpp:335`, em `DesktopTheme`) passou sem achado
  ao trocar as duas chamadas por casts diretos em memória. Uma função em namespace anônimo também
  passou quando a única outra ocorrência do nome era um método de outra classe. Fecha quando o lint
  recusar esses dois casos e aceitar os controles com chamadas às funções.
- **[B] 3.22-B2:** a leitura de literais deixa passar RTTI real e acusa texto dentro de literal cru.
  `strip_comments_and_strings` (`tools/qt-library-harness/qt_lint.py:40`, :53) tratou o apóstrofo de
  `1'000` como início de literal de caractere e ocultou um `typeid(k)` na linha seguinte.
  Em `R"cpp("typeid(x)")cpp"`, tratou as aspas internas como delimitadores e acusou `typeid`.
  Fecha quando os casos isolados detectarem o RTTI real na linha certa e aceitarem o literal cru.
- **[B] 3.22-B3:** a lista de arquivos do C5245 exclui unidades de tradução tocadas pelos temas.
  `touched_files` (`tools/qt-library-harness/qt_lint.py:203`) deixa fora, por exemplo,
  `src/yuzu/util/controller_navigation.cpp` e `src/yuzu/configuration/configure_input_player.cpp`,
  ambos alterados em `9fe79458` (3c). Fecha quando a seleção cobrir as unidades tocadas pelos temas
  e uma função interna sem uso num caminho antes omitido fizer o lint sair com erro.
- **Fora do diff:** nada.

**Rodou:** leitura da faixa `b52bf89^..12e5f52` e do relato 3.23, quatro sondas dirigidas em memória
(dois escapes de C5245, um escape e um falso positivo de RTTI) e `git diff --check`.
**Não rodou:** harnesses, auto-teste do lint, mutações e `msvc-check` já registrados em 3.23.
O build MSVC completo segue pendente no Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3.26 Relato: delta 3.22-B1..B3 em qt_lint.py (codador, 2026-11-25; `bda1c61`)

```text
Item: 3.22 (delta 3.22-B1..B3). Commits: `bda1c61` (1 commit). Relato: `desenho-tecnico-ui-temas.md` 8 (3.26).
Harnesses: `qt-library-harness`: 9 casos / 798 asserções (100%) e 9 casos / 812 asserções (150%), Qt 6.4.2 + `qt_lint`: 262 RTTI / 24 C5245, auto-teste passou.
Mutações: 3.22-B1 sonda em `style_apply.cpp` (`AsBackgroundLayer` trocada por cast direto) cai em `style_apply.cpp:335`; 3.22-B3 sonda em `controller_navigation.cpp` (`UnusedProbe`) cai em `controller_navigation.cpp:274`; 3.22-B2 (`1'000` + `typeid` na linha 2, `R"cpp("typeid(x)")cpp"`) e escapes de 3.22-B1 no auto-teste do `qt_lint`.
msvc-check: não rodado (só `tools/qt-library-harness/qt_lint.py` foi alterado).
Não compilou na nuvem: nenhum.
Só o Windows confirma: build MSVC completo (`main_window.cpp` inteiro).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: nenhuma.
Parei por: fim da entrega.
```

**Leitura do planejador (2026-11-25).** Veredito: segue ao revisor. Conferi: 1 commit limpo em `tools/qt-library-harness/qt_lint.py` (`bda1c61`), `qt_lint.py` rodado aqui (262 RTTI / 24 C5245, auto-teste passou), `docs_check.py --check`, `--commits` e `code_index.py --check` com 0 problemas; as três sondas/mutações de 3.22-B1..B3 constam no relato e no auto-teste. Discordo de: nada que bloqueie.

### 3.27 Parecer do delta de 3.22-B1, 3.22-B2 e 3.22-B3 sobre `bda1c61` (revisor, 2026-11-25)

**Veredito:** bloqueado. [B] abertos: `3.22-B1` e `3.22-B3`. `3.22-B2` fechado pelos casos de
`1'000` e do literal cru no auto-teste (`tools/qt-library-harness/qt_lint.py:268`, execução registrada em 3.26).

- **[B] 3.22-B1:** `has_free_reference` (`tools/qt-library-harness/qt_lint.py:141`) ignora uma chamada
  válida a `N::helper()` quando `helper` é a função `static` do próprio namespace `N`. As chamadas
  `s. helper()` e `S :: helper()` contam como uso de uma função livre homônima, embora chamem
  membros. As três sondas reproduziram os resultados. Fecha quando o lint aceitar o uso
  qualificado da função interna e recusar a função sem uso diante de membros homônimos com espaços
  ou comentários junto aos operadores.
- **[B] 3.22-B3:** `collect_touched_files` e `git_modified_cpp`
  (`tools/qt-library-harness/qt_lint.py:245`, :309) deixam de fora unidades da entrega quando a árvore
  está limpa e o último commit só toca documentação. Na ponta `5e7a669d`, a seleção ficou sem
  `src/yuzu/configuration/configure_per_game.cpp` (`e35ec1aa`) e
  `src/yuzu/configuration/configure_per_game_addons.cpp` (`d6333ec1`). A sonda em
  `controller_navigation.cpp` registrada em 3.26 cobre um dos caminhos adicionados à lista fixa.
  Fecha quando a seleção cobrir também as unidades já entregues com árvore limpa e um commit de
  documentação na ponta. Um caso com função interna sem uso numa dessas unidades deve sair com erro.
- **[D] 3.22-D1:** o ramo de literal de caractere em `strip_comments_and_strings`
  (`tools/qt-library-harness/qt_lint.py:112`) perde a quebra de linha em uma continuação com
  barra invertida. A sonda detectou `typeid` na linha 2 em vez da 3. Alternativa: preservar a quebra
  de linha nesse ramo como já se faz com strings.
- **Fora do diff:** nada.

**Rodou:** leitura da faixa `bda1c61^..bda1c61` e do relato 3.26, quatro sondas unitárias em memória
(três de referência C5245 e uma de linha RTTI), uma conferência da seleção C5245 na ponta limpa,
um controle de sintaxe C++ e `git diff --check`.
**Não rodou:** harness, auto-teste do lint e mutações já registrados em 3.26.
O build MSVC completo segue pendente no Windows.

### 3.29 Relato: último delta 3.22-B1, B3 e D1 em qt_lint.py (codador, 2026-11-25; `1b19fa7`)

```text
Item: 3.22 (delta 3.22-B1, 3.22-B3 e 3.22-D1). Commits: `1b19fa7` (1 commit). Relato: `desenho-tecnico-ui-temas.md` 8 (3.29).
Harnesses: `qt-library-harness`: 9 casos / 798 asserções (100%) e 9 casos / 812 asserções (150%), Qt 6.4.2 + `qt_lint`: 262 RTTI / 26 C5245, auto-teste passou.
Mutações: 3.22-B1 (`N::helper()` aceita `[]`; `s. helper()` e `S :: helper()` recusadas `[(1, 'helper')]`); 3.22-B3 (sonda em `configure_per_game.cpp` cai na linha 208 com árvore limpa); 3.22-D1 (`'\\\n'` + `typeid` cai na linha 3).
msvc-check: não rodado (só `tools/qt-library-harness/qt_lint.py` foi alterado).
Não compilou na nuvem: nenhum.
Só o Windows confirma: build MSVC completo (`main_window.cpp` inteiro).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: nenhuma.
Parei por: fim da entrega.
```

**Leitura do planejador (2026-11-25).** Veredito: segue ao revisor. Conferi: 1 commit limpo em `tools/qt-library-harness/qt_lint.py` (`1b19fa7`), `qt_lint.py` rodado aqui (262 RTTI / 26 C5245, auto-teste passou), `docs_check.py --check`, `--commits` e `code_index.py --check` com 0 problemas; os três itens (`3.22-B1`, `3.22-B3` e `3.22-D1`) cobertos no diff, no auto-teste e nas sondas do relato. Discordo de: nada que bloqueie.

### 3.30 Parecer do delta de 3.22-B1, 3.22-B3 e 3.22-D1 sobre `1b19fa7` (revisor, 2026-11-25)

**Veredito:** bloqueado. [B] aberto: `3.22-B1`.

- **[B] 3.22-B1:** `is_valid_free_occurrence` (`tools/qt-library-harness/qt_lint.py:143`) trata
  `return ::N::helper();` como se `return` fizesse parte do qualificador. A sonda marcou
  `N::helper` como sem uso apesar da chamada válida. Em `s./*…*/helper()`, um comentário de
  121 caracteres entre o ponto e o nome esconde o operador da janela de 120 caracteres e faz
  o lint aceitar uma função livre homônima sem uso. Os casos originais de 3.27 passaram segundo
  3.29. Fecha quando as sondas aceitarem a chamada com `::N::` após `return` e recusarem o
  homônimo livre com o comentário longo, preservando os controles de 3.27.
- **3.22-B3 fechado.** Em `3afcfcaa`, com árvore limpa e commit de documentação na ponta,
  `collect_touched_files` (`tools/qt-library-harness/qt_lint.py:338`) selecionou as 25 unidades
  C++ tocadas pelos temas desde `4341aa6c`, inclusive os dois arquivos de propriedades por jogo.
  A recusa da função sem uso em `configure_per_game.cpp` consta em 3.29.
- **3.22-D1 incorporado.** A continuação no literal de caractere preserva a quebra de linha
  (`tools/qt-library-harness/qt_lint.py:113`), com a linha de `typeid` conferida no auto-teste
  registrado em 3.29.
- **Fora do diff:** nada.

**Rodou:** leitura da faixa `1b19fa7^..1b19fa7` e do relato 3.29, três sondas de C5245 em memória
(dois casos que falham e um controle com `->` e comentário), um controle de sintaxe C++, conferência
da seleção de 25 unidades na ponta limpa e `git diff --check`.
**Não rodou:** harness, auto-teste do lint e mutações já registrados em 3.29.
O build MSVC completo segue pendente no Windows.


### Entrega 3.22 Fechamento do parecer 3.21 e das paradas do build (planejador, 2026-11-20)

Entrega 3 (3a a 3c e deltas) aprovada; falta o Windows e a 3d. O build MSVC do usuário parou duas vezes em código que a nuvem não compila com as regras do projeto (`5e72c3f`, `2002083`; `validation-log.md`). Num pedido de harness, um commit cada:

1. O `qt-library-harness` compila com `QT_NO_CAST_FROM_ASCII` e `QT_NO_CAST_TO_ASCII`, como o alvo `qt_common` (`src/qt_common/CMakeLists.txt`); hoje não as define e o C2280 só apareceu no MSVC.
2. Lint barato no `run.sh` do harness: recusa `dynamic_cast` e `typeid` em `src/yuzu/` e `src/qt_common/` (o projeto compila com `/GR-`) e função de ligação interna sem uso nos arquivos tocados (o C5245); caso negativo no próprio lint.
3. 3.14-D2: `ExerciseThemeStyle` com regra de `QTreeView`/`QListView` na folha do aplicativo e asserção na vista filha (`GameList::CollectionPart()`), não só na raiz; mutação que tira a regra de `QAbstractItemView` cai.

O que nada disso cobre (`main_window.cpp` inteiro, por exemplo) continua só no build do Windows.

### Entrega 3.25 Fechamento do parecer 3.24 (planejador, 2026-11-25)

Os três bloqueantes conferidos em `tools/qt-library-harness/qt_lint.py` e aceitos (sem [D]); `b52bf89` (`QT_NO_CAST_*`) e `12e5f52` (`3.14-D2`) ficam como estão. Delta em um commit no `qt_lint.py`:

1. **`3.22-B1` (`find_unused_internal`):** cobrir `static` em escopo de namespace nomeado (não só profundidade 0, pegando `AsBackgroundLayer` em `style_apply.cpp:335` quando sem chamada) e não contar acesso de membro (`.nome`, `->nome`) nem qualificação de outro tipo (`Outro::nome`) como uso de função livre interna; auto-teste recusando os dois escapes e aceitando os controles com chamada.
2. **`3.22-B2` (`strip_comments_and_strings`):** não abrir literal de caractere em separador de dígitos C++ (`1'000`) e tratar literais crus (`R"delim(...)delim"`), preservando contagem de linhas; auto-teste recusando `typeid` após `1'000` na linha certa e aceitando `R"cpp("typeid(x)")cpp"`.
3. **`3.22-B3` (`touched_files`):** incluir `src/yuzu/util/controller_navigation.cpp` e `src/yuzu/configuration/configure_input_player.cpp` na lista fixa e somar os `.cpp` de `src/yuzu/` e `src/qt_common/` modificados no working tree / último commit quando `git` estiver disponível; provar com mutação numa dessas unidades antes omitidas que o lint sai com erro.

### Entrega 3.28 Fechamento do parecer 3.27 (planejador, 2026-11-25; decisão do usuário)

`3.22-B2` fechado. Por decisão do usuário, `3.22-B1`, `3.22-B3` e a deixa `3.22-D1` entram juntos num último delta em `tools/qt-library-harness/qt_lint.py` (1 commit):

1. **`3.22-B1` (`has_free_reference`):** guardar a pilha de namespaces nomeados ao achar `static` e aceitar chamada qualificada pelo próprio namespace (`N::helper()`, inclusive com espaços junto a `::`); recusar acesso de membro (`.`, `->`) e qualificação de outro tipo (`S :: helper()`) mesmo com espaços ou comentários (já virados espaço) junto aos operadores. Auto-teste com os três casos de 3.27.
2. **`3.22-B3` (`collect_touched_files` / `git_modified_cpp`):** incluir `src/yuzu/configuration/configure_per_game.cpp` e `src/yuzu/configuration/configure_per_game_addons.cpp` na lista fixa e cobrir os `.cpp` tocados na branch desde a base (`git diff --name-only origin/dev...HEAD` quando disponível, além do working tree), para não depender de o último commit tocar C++. Provar com sonda numa dessas unidades com árvore limpa e commit de docs na ponta.
3. **`3.22-D1` (`strip_comments_and_strings`):** preservar `\n` em continuação `\` dentro de literal de caractere, como já faz em string; auto-teste conferindo o número da linha do `typeid` seguinte.

<!-- moved from docs/desenho-tecnico-ui-temas.md: entregas encerradas e rascunho adiado para 1.1 -->

### Entrega 2.1 Leitor do manifesto e nomes de catálogo

O leitor tipado resolve variantes e faixas de largura. O esquema em `docs/config/theme-v1.schema.json` documenta a forma do manifesto. O leitor também verifica invariantes que dependem da árvore resolvida, como unicidade de IDs e a presença de uma coleção ou host por camada. As três amostras do harness exercitam o formato. A integração com widgets, a descoberta de pacotes e a verificação dos recursos no sistema de arquivos são trabalhos seguintes. O leitor recebe dados em memória e trata referências a imagens como dados.

Para jogos extraídos em pasta, o catálogo usa o título válido retornado pelo loader, o ID real do programa em 16 dígitos hexadecimais quando disponível e, por último, o nome da pasta do `main`. Para um arquivo avulso sem título, usa o nome do arquivo. Preservar o ícone local quando disponível e recorrer ao ícone padrão se ausente. A convenção de mídia local da seção 10 permite complementar a arte pelo ID quando ele estiver disponível.

### Entrega 3.31 Encerramento de 3.22 (planejador, 2026-11-25; decisão do usuário)

Entrega **3.22 encerrada** (`b52bf89..12e5f52`, `bda1c61`, `1b19fa7`): `QT_NO_CAST_FROM_ASCII`/`QT_NO_CAST_TO_ASCII` ativos no `qt-library-harness`, `3.14-D2` verificada na vista filha, `3.22-B2`, `3.22-B3` e `3.22-D1` fechados. O resíduo de `3.22-B1` (chamada qualificada com `::N::` logo após `return` e comentário acima de 120 caracteres entre `.`/`->` e o nome) fica como **limitação declarada** do lint barato em regex em `tools/qt-library-harness/qt_lint.py` (regra das duas rodadas, `plan.md` 4; o build MSVC segue como conferência definitiva de C5245). Desenhos, relatos e pareceres 3.22 a 3.30 arquivados no registro.

### Futuro: vídeo e efeitos sobre mídia (aberto, sem pedido; usuário, 2026-11-19)

Fora da v1. Lugar: depois da entrega 4 (provedor de mídia da seção 10), como formato 1.1. Rascunho do planejador, ainda sem revisão.

- **Folha `video`** (biblioteca): `source` só `package:<caminho>`, validado como os ícones (contido, com teto de bytes, de duração e de resolução); `loop`, `fit`, sem áudio na v1.1. O retângulo é o do nó: para não cobrir o fundo todo, basta pôr a folha num contêiner ou num `stack` com o tamanho desejado, sem gramática nova de posição.
- **`effects`** em `image` e `video`, lista ordenada e fechada: `fade` (máscara em gradiente nas bordas: lados e largura em px lógicos), `fog` (cor com alfa em gradiente, generalizando o `scrim` da seção 10), `dim` e `desaturate` (0 a 1), `tint` (cor e força), `blur` (raio limitado). Valor fora da faixa é erro com caminho JSON.
- **Custo:** quadro limitado a 30 por segundo e à resolução física do retângulo; `blur` por redução e ampliação, não por filtro de pixel; nada de `QGraphicsEffect` por quadro. Com a biblioteca oculta ou o jogo aberto, o decodificador para e libera memória (seção 6); movimento reduzido mostra o primeiro quadro parado. Medida na entrega 6: idle e memória contra o mesmo tema sem vídeo.
- **Fallback:** vídeo ausente, inválido ou sem decodificador cai na imagem seguinte da cadeia ou na cor, com uma linha de log.
- **A decidir antes do desenho fechado:** a dependência nova (`Qt6Multimedia` e o backend de vídeo no Windows), o formato aceito e o teto de duração.
- **Pacote de exemplo:** o tema da casa, no tom do README, com um loop **original** feito para o projeto (vai na release, então sem conteúdo de terceiros nem rosto de pessoa real). Clipes de terceiros ficam na pasta `themes/` do usuário.
- **Aceite:** o vídeo do Will Smith comendo macarrão, em loop, mudo, num retângulo à direita da grade, com `fade` nas bordas e `fog` atrás do título; pausado e liberado durante o jogo; a mesma tela com o arquivo apagado mostra a imagem de fallback.

<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.1 Rascunho de desenho: teclado na tela e retorno ao frontend (planejador, 2026-11-25)

Classe: **contrato** (fronteira de foco/entrada entre jogo e frontend em `ControllerRouter` e `MainWindow`; fecha "Entrada e movimento" da seção 10). Base conferida: `src/yuzu/theme/controller_router.{h,cpp}`, `src/yuzu/game/search_field.h`, `src/yuzu/main_window.cpp:959-969, 1430-1448`.

1. **Teclado na tela na busca (`src/yuzu/theme/search_keyboard.{h,cpp}`):**
   - `QDialog` modal leve (sem depender do applet do Switch), com grade de teclas `A`–`Z`, `0`–`9`, `Espaço`, `Apagar`, `Limpar` e `Concluir` (textos via `tr()` e `RetranslateUI`; botões sem tamanho fixo apertado para funcionar a 150%).
   - Navegação: D-pad/analógico move na grade com wrap nas bordas (via `ControllerRouter` já existente, que envia setas ao `activeModalWidget`); `A` aciona a tecla focada escrevendo no `GameListSearchField` (`SetFilterText`); `B` fecha e devolve o foco ao acionador (`GameListSearchField` ou coleção).
   - Acionamento: `ControllerRouter::Env::open_search` (`X`) foca `GameListSearchField` e abre `SearchKeyboard`. Digitação pelo teclado físico em `GameListSearchField` não muda e não abre o teclado na tela.
2. **Retorno ao frontend durante o jogo (`controller_router.{h,cpp}`, `main_window.cpp`, `hotkeys.cpp`):**
   - Nova ação configurável `"Return to Frontend"` em `Main Window` via `hotkey_registry.GetControllerHotkey` (mesmo mecanismo de `Exit Fullscreen` em `main_window.cpp:1436`, sem botão fixo no código).
   - Estado explícito `frontend_menu_during_game` (e `paused_by_frontend_return`) na `MainWindow`: ao acionar com `emulation_running`, pausa se estava rodando, marca `frontend_menu_during_game = true`, traz a janela principal/menu (`theme_host->ShowMainMenu()` ou foco da biblioteca em janela separada) e faz `env.game_owns_input` retornar `false` (liberando o `ControllerRouter`).
   - **Sem vazar botão ao jogo:** enquanto `frontend_menu_during_game` for `true`, a emulação permanece pausada; ao retomar (fechar menu por `B` ou ação "Continuar"), `ControllerRouter::StopRepeat()` limpa qualquer repetição, `ControllerRouter` exige soltura dos botões de menu (ou ignora eventos até `pressed == false` do botão de saída) antes de devolver `game_owns_input = true`, focar `render_window` e chamar `OnStartGame()` se `paused_by_frontend_return`. `OnStopGame()` limpa os dois flags.
3. **Testes (`qt-library-harness`, sem HID real):**
   - `X` abre `SearchKeyboard`; setas navegam na grade; `A` insere letras e filtra `GameList`; `Apagar`, `Limpar` e `Concluir` agem; `B` fecha e devolve foco; roda a 100% e 150%; mutações em tecla/foco caem.
   - Transição `game_owns_input` `true → false → true`: botão com `true` não age no router; ao abrir menu (`false`), router navega e inicia repetição; ao retomar (`true`), repetição para e o botão de saída não dispara ação extra; mutação que não limpa repetição ou vaza comando cai.
   - **Só Windows confirma:** `ControllerShortcut` real durante jogo em tela cheia e janela separada (sem vazar botão ao jogo).

### 4a.1 Rascunho de desenho: manifesto 4.0, política 4.0e e provedor de mídia (planejador, 2026-11-25)

Classe: **contrato** (estende `Manifest`/`ThemeChoice`, política de carga `4.0e` e cria o provedor de mídia assíncrono da seção 10; primeira fatia da Entrega 4, antes dos widgets de Estúdio/Sala em `4b`). Base conferida: `src/yuzu/theme/manifest.{h,cpp}`, `src/yuzu/theme/choice.{h,cpp}`, `src/yuzu/theme/image.{h,cpp}`, `src/qt_common/game_list/library_metadata.{h,cpp}`.

1. **Manifesto e resolvedor (`manifest.{h,cpp}`, `choice.{h,cpp}`, `docs/config/theme-v1.schema.json`):**
   - `Node`: `align` (`start`|`center`|`end`, eixo horizontal e vertical) em `image`; `effects` em `image` (`fade` com `sides` e `width`, `fog` com `color`/`sides`/`width`, `dim` com `amount` 0..1); `rowFields` em `collection` (`title`, `programId`, `fileType`, `size`, `playTime`, `icon` com `size` 16..64 padrão 24, `ordinal`, cada um com `line` 1|2 e `align` `start`|`end`); `cardRows` (bool), `tilt` (−45..45) e `tiltStep` em `collection`; `emphasis` (`normal`|`primary`) em `actions`; `minSize` e `maxSize` (`[w, h]`, 0 = sem limite) em qualquer nó; `sources` aceita `"logo"`; `field` aceita `"description"`.
   - `Style`: `accentGradient` (par `#RRGGBB`), `focusGlow` (px lógicos ≥ 0), `accentFrom` (`"cover"`).
   - `Layer`: `options` (mapa grupo → escolhas `{target, set, style?}`); valida cada escolha isolada, a combinação dos padrões e recusa conflito entre grupos (mesmo nó e propriedade) com os dois caminhos JSON. Breakpoints aceitam `minAspect` e `maxAspect` opcionais ao lado de `maxWidth`. `ResolveLayout` passa a receber `(layer, variant, selected_options, width, height)` na ordem: `base → variante → grupos de options na ordem declarada → breakpoint → acessibilidade`.
   - `ThemeChoice`: ganha `std::map<std::string, std::string> ui_options, library_options` em `FormatChoice`/`ParseChoice`, preservando compatibilidade com JSON v1 sem esses campos.
2. **Política "carregar o que der" (`4.0e`):**
   - `ParseManifest` retorna `{Manifest, std::vector<Warning>}` (ou `Error`). Cada `Warning` traz `json_path`, `raw_value`, `clamped_value` e `message`. Números fora da faixa (`neighborScale`, `overlap`, `visibleNeighbors`, `tilt`, `tiltStep`, `icon.size`, `radius`, `focusGlow`, `dim`, alfas, `minSize`/`maxSize`) são ajustados ao limite mais próximo com `Warning`; `minSize > maxSize` vale o máximo com `Warning`. Erros estruturais (tipo errado, enum desconhecida, ID repetido, cardinalidade, `order` incompleto, versão futura, conflito de `options`, recurso fora da pasta) seguem recusando com `Error`.
3. **Metadados `description` e `MediaProvider` (`library_metadata.{h,cpp}`, `src/yuzu/theme/media_provider.{h,cpp}`):**
   - `LibraryMetadata` acrescenta `QString description` lido de `vibeden-game.json` e `metadata.json` com precedência por campo (cópia > ID).
   - `DesktopTheme::MediaProvider` (QObject na thread da UI + decodificação fora da thread da UI via `QThreadPool` com concorrência limitada):
     - Resolve `sources` (`cover`, `screenshot`, `logo`, `icon`, `package:<caminho>`) buscando em `<dados do usuário>/media/<ID 16 hex maiúsculos>/` (`cover.png|jpg`, `screenshot.png|jpg`, `logo.png|jpg`; ID zero pula busca por ID; arquivo ausente ou inválido avança na cadeia).
     - Carrega da origem em resolução original, escala para `(largura, altura) * DPR` com `contain` ou `cover` (recorte após escalar), aplica `effects` estáticos (`fade`, `fog`, `dim`) e extrai cor dominante (`accentFrom: "cover"`, com luminância/contraste mínimo da seção 10) **uma única vez na decodificação**.
     - Guarda `QImage` pronto (e a cor dominante) num cache LRU em memória com teto de bytes (64 MiB); cria `QPixmap` só na thread da UI.
     - Cada pedido carrega `(entry_key, generation, request_id)`; entrega com geração ou chave obsoleta é descartada (contador exposto para teste). `Suspend()`/`CancelAll()` cancela pendentes para `BootGame` (seção 6) e `Resume()` reabilita.
4. **Testes (`theme-manifest-harness` e `qt-library-harness`):**
   - Fixture `vitrine` (`4.0`) + `options`, conflito entre grupos (erro com os dois caminhos), `minAspect`/`maxAspect`, `rowFields`/`cardRows`, `tilt`, `minSize`/`maxSize`, `accentGradient`/`focusGlow`, `ThemeChoice` com e sem `options`.
   - `4.0e`: casos de faixa (`neighborScale` 0, `overlap` 1, `minSize > maxSize`) conferem valor ajustado + `Warning` com caminho JSON; estruturais seguem recusados.
   - `MediaProvider`: cadeia `sources` (inclusive ID zero pulando pasta), `description` (cópia > ID), `effects` alterando pixels esperados, `accentFrom: "cover"` extraindo cor dominante, resposta atrasada de geração antiga descartada (zero publicação após `CancelAll`/troca de geração); mutação em cada regra cai.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.2 Parecer do desenho sobre `ae2a7596` (revisor, 2026-11-25)

**Veredito:** bloqueado. [B] abertos: `3d-B1` a `3d-B3`.

- **[B] 3d-B1:** o atalho observa botões já publicados ao jogo. `ControllerShortcut::ControllerUpdateEvent`
  (`hotkeys.cpp:189`) lê o mesmo `GetNpadButtons` de `npad.cpp:443` e aciona a UI por fila
  (`main_window.cpp:1439`). Pausar depois ou bloquear só o router deixa escapar a entrada inicial.
  Fecha com ponto de consumo antes da entrega ao jogo, identidade de dispositivo e regra para todos
  os botões retidos, inclusive combinações parciais, desconexão e retomada. O teste deve observar o
  estado entregue ao jogo na abertura e na saída, em controle completo e handheld.
- **[B] 3d-B2:** falta uma transição única de pausa, foco e saída. A janela única esconde
  `LibrarySurface` no boot (:2126), `ShowMainMenu` só oferece Configurações (`theme_host.cpp:133`)
  e `OnPauseContinueGame` (:3159) pode retomar por fora. Fecha com estados de janela única/separada e
  fullscreen, motivo de pausa preservado, saída explícita do menu e limpeza no término real da
  sessão (:2260), inclusive parada cancelada e eventos enfileirados da sessão anterior.
- **[B] 3d-B3:** o modal muda o alvo de setas, A e B, mas `ControllerRouter::Press`
  (`controller_router.cpp:151`) ainda chama comandos globais como X e Y. O campo pode estar oculto
  (`game_list.cpp:210`). Fecha com roteamento exclusivo do modal, política para campo ausente/oculto e
  retorno ao acionador vivo ou à coleção tanto no B quanto em Concluir. Testar X repetido,
  cancelamento, troca de foco e teclado físico sem lançamento acidental.
- **[D] 3d-D1:** a lista persistida de atalhos vem de `UISettings::default_hotkeys`
  (`qt_config.cpp:252`). Incluir ida e volta por Configurar atalhos, inclusive atalho vazio e conflito.
- **Fora do diff:** nada.

**Rodou:** só leitura do desenho e dos caminhos citados. **Não rodou:** harness ou Windows, desenho sem implementação.

### 4a.2 Parecer do desenho sobre `ae2a7596` (revisor, 2026-11-25)

**Veredito:** bloqueado. [B] abertos: `4a-B1` a `4a-B7`.

- **[B] 4a-B1:** o mapa de opções carece de representação com ordem e padrão explícitos.
  `manifest.cpp:17` usa `nlohmann::json`. Uma variante pode substituir a árvore (:450) e remover
  um alvo válido na base. Fecha com ordem persistente, regra para escolha salva ausente/obsoleta,
  conflito inclusive em `style` e validação da composição efetiva antes da troca. Cobrir alvo
  ausente na variante e recurso usado só por escolha fora do padrão.
- **[B] 4a-B2:** dois breakpoints de mesma largura podem casar por proporção, e resize só por
  altura tem de mudar a escolha. Hoje `ResolveLayout` usa `lower_bound(width)` (`manifest.cpp:493`)
  e `ThemeHost::OnWidthChanged` compara ponteiros. Fecha com dimensões por camada, regra de fronteira
  e desempate e identidade estável da resolução. Testar cruzamento por altura e arraste dentro da faixa.
- **[B] 4a-B3:** o limite mais próximo pode ser inválido. `neighborScale > 0` e `overlap < 1`
  (`manifest.cpp:155–160`) excluem os extremos, e zero em `maxSize` significa ilimitado.
  Fecha com valores seguros e representáveis, regra por eixo e aviso com campo lido/usado.
  Conferir os valores efetivamente consumidos e coerência entre esquema de entrada e leitor.
- **[B] 4a-B4:** em 4.0e, mídia opcional cai na cadeia, pacote inválido é recusado e abertura
  recupera a camada afetada. 4a.1 diz que arquivo inválido avança, inclusive `package:`; hoje
  `LoadPackage` rejeita o pacote inteiro e `MainWindow::ApplyTheme` só avisa (:1018). Fecha com regra por origem,
  recuperação por camada sem perder a camada válida e avisos ligados a arquivo, log e contador
  em Aparência. Testar troca, abertura e Clássico inválido.
- **[B] 4a-B5:** `entry_key` e geração podem permanecer iguais em resize, mudança de DPR ou
  troca do arquivo. Fecha com identidade da origem/revisão, tamanho físico, enquadramento e
  efeitos para cache, pedido mais recente por receptor vivo e invalidação no cancelamento.
  Testar mesma entrada com duas respostas invertidas, receptor destruído e suspender/retomar.
- **[B] 4a-B6:** o teto LRU limita só imagens prontas. A leitura original, o intermediário de
  `cover` e a fila podem excedê-lo. `ReadPackageImage` já limita dimensão e `package.cpp:348`
  valida origem contida. Fecha com limites de entrada, saída, pico simultâneo e fila, além
  de ler `package:` pelo índice validado. Testar arte gigante/extrema e caminho fora da raiz.
- **[B] 4a-B7:** a seção 10 exige origem codificada sem miniatura prematura. `worker.cpp:219`
  e `GameListItemPath` (`game_list_p.h:117`) ainda criam a miniatura no caminho de varredura. Fecha com
  transporte da origem e sinopse pelo modelo, precedência por cópia e migração dos consumidores
  antes de retirar `DecorationRole`. Testar zero decodificações na coleção textual e arte acima
  de 64 px a 150%, com cache desligado e duas cópias ou ID zero.
- **[D] 4a-D1:** a seção 10 define luminância da superfície, mas falta o limiar de contraste para
  `accentFrom`. Fixar o par texto/fundo e conferir o fallback para `accent` sem capa ou contraste.
- **Fora do diff:** nada.

**Rodou:** só leitura de 4.0–4.0e, seção 10 e caminhos citados. **Não rodou:** harness ou Windows, desenho sem implementação.

### Evidências do parecer 3d.5

Base de código `3a07959`. Os casos a seguir complementam o parecer em `desenho-tecnico-ui-temas.md`.

- **3d-B1, ordem das amostras:** `GetGameNpadButtons` e `TriggerOnChange`
  (`src/hid_core/frontend/emulated_controller.cpp:1813,1873`) capturam NPad, Home, Capture e
  conexão antes do mutex de `FilterNpad`. Uma leitura antiga sem Plus pode ficar suspensa
  enquanto chega a leitura nova com Plus, que fecha a combinação. Após armar a guarda, a
  amostra antiga pode entrar no filtro e liberar a entrega embora Plus nunca tenha soltado.
  A sonda C++23 com o cabeçalho real reproduziu o desarme e um segundo disparo ao ler Plus
  novamente. Ela controla a ordem das chamadas e não executa as threads do emulador. A máscara
  de turbo também chega antes da guarda, portanto um intervalo desligado pode valer como
  soltura física. Cobrir amostra atrasada e turbo nos dois pontos de entrada.
- **3d-B1, entrada compartilhada:** `FilterNpad` mantém apenas os botões do atalho
  (`return_to_frontend_filter.h:90–115`). A sonda abriu com Plus e confirmou que B ainda
  apertado passa no primeiro estado devolvido ao jogo quando Plus está solto. Pelo teclado o
  menu pode abrir sem travar filtro algum, e `ArmReleaseGuard` só age se já houver trava (:62).
  `Configure` (:31) zera a trava ao voltar de Configurações
  (`src/yuzu/main_window.cpp:3731,3764`). Home e Capture participam da combinação, mas
  `ButtonPoller::OnButtonStateChanged` (`src/core/hle/service/am/button_poller.cpp:61`) ainda
  recebe os valores crus de ambos os dispositivos. Conferir o estado entregue a cada consumidor
  ao fechar a combinação e ao retomar, inclusive quando outro botão fecha o menu e após aplicar
  configurações.
- **3d-B2, menu e janela:** `ControllerRouter::Blocked`
  (`src/yuzu/theme/controller_router.cpp:52`) recusa os eventos enquanto o predicado instalado
  na janela (:961) retorna `emulation_running`. Pausar não limpa esse flag, então D-pad, A e B
  não interagem com o menu. O fixture de busca usa `game_owns_input = false` e o teste da
  máquina pura não passa pelo menu da janela. No Qt 6.4.2, `QMenuPrivate::activateAction`
  fecha o popup antes de ativar a ação, e `QMenu::hideEvent` emite `aboutToHide`
  ([`qmenu.cpp`](https://github.com/qt/qtbase/blob/v6.4.2/src/widgets/widgets/qmenu.cpp#L1419)).
  Em `ShowFrontendReturnMenu` (:3277–3303), a ação só marca o flag depois de a retomada ter
  sido agendada. O timer sem identidade de menu/sessão pode executar dentro do diálogo de
  Configurações ou confirmação de parada, ambos modais, e alterar estado mesmo se a parada
  for cancelada. `OnAppFocusStateChanged` (:1567) também chama `OnStartGame` sem consultar
  o menu. Cobrir A/B, Configurações, cancelar/confirmar parada, perda/retorno de foco e descarte
  de saída enfileirada, passando pelo fluxo de produção.
- **3d-B3, restauração:** `InitializeTheme` (:964–980) chama `SetFilterVisible(true)`, que
  altera a preferência em `GameList` e pode inserir o campo no layout de tema que o omite
  (`src/yuzu/game/game_list.cpp:187`). Nenhum dos fechamentos restaura esse estado temporário.
  Se o acionador e a vista armazenada ficarem ocultos, `SearchKeyboard::done`
  (`src/yuzu/theme/search_keyboard.cpp:80`) não consulta o `CurrentView` novo. O caso físico
  de `theme.cpp:1714` confere texto e modal, sem contar `BootGame`. Em uma lista já populada
  com resultado único, a soltura de Return chega a `ActivateSingleFilterResult`
  (`src/yuzu/game/search_field.cpp:26`). Exercitar a confirmação explícita existente e contar
  zero chamadas para as teclas usadas apenas para editar ou fechar o modal.
- **3d-B4, vida do receptor:** `ConfigureReturnToFrontendFilters` (:3215) registra um
  callback com `this` nos dois controladores globais e o filtro pode copiá-lo para fora
  do mutex (:116–123). `EndSession` só troca a geração, sem remover o callback, e
  `MainWindow::~MainWindow` (:562) não revoga o registro. `src/yuzu/main.cpp:203` cria a
  janela local e `src/qt_common/qt_common.cpp:53` mantém o sistema global. A geração
  protege o slot de sessão antiga após o enfileiramento. Ela não protege o ponteiro usado
  para enfileirar. Exercitar fechamento com callback já copiado e entrada quando o menu
  ainda não tem sessão.

<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.4 Relato: teclado na tela e retorno ao frontend (codador, 2026-11-25; `afee0ce..3a07959`)

```text
Item: 3d. Commits: `afee0ce..3a07959` (5 commits). Relato: `desenho-tecnico-ui-temas.md` 8 (3d.4).
Harnesses: `qt-library-harness`: 9 casos / 900 asserções (100%) e 9 casos / 914 asserções (150%), Qt 6.4.2 + `qt_lint`: 265 RTTI / 27 C5245, auto-teste passou.
Mutações: 3 de 3 derrubadas por asserção (3d-B1 guarda de soltura cai em `theme.cpp:1582`; 3d-B2 `session_gen` cai em `theme.cpp:1611`; 3d-B3 porta modal `Y` cai em `theme.cpp:1671`).
msvc-check: `msvc-check: 14 file(s): 5 checked, 0 partial, 9 not checked, 0 failed; 0 finding(s); 2 non-C++ file(s) out of scope; 0 informational C4244 line(s)`.
Não compilou na nuvem: `uisettings.cpp`, `uisettings.h`, `main_window.cpp`, `main_window.h`, `emulated_controller.cpp`, `emulated_controller.h`, `npad.cpp` (os 4 últimos não linkados no harness; `game_list.cpp`, `controller_router.*` e `search_keyboard.*` compilaram no `qt-library-harness`).
Só o Windows confirma: build MSVC completo; `ControllerShortcut` real para `"Return to Frontend"` em fullscreen e janela separada; ida e volta em Configurar atalhos (vazio e conflito).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (`ReturnToFrontendFilter` roda 1 vez por leitura de NPad e por evento de botão).
Lacunas locais decididas: lógica pura extraída para `ReturnToFrontendFilter` (`src/hid_core/frontend/return_to_frontend_filter.h`) e `FrontendReturnMachine` (`src/yuzu/theme/frontend_return.h`); `ControllerRouter::StopRepeat()` tornado público; `SearchKeyboard::done` restaura foco de forma síncrona após `QDialog::done`.
Parei por: fim da entrega.
```

**Leitura do planejador (2026-11-26).** Veredito: segue ao revisor. Conferi: 5 commits separados e limpos (`afee0ce..3a07959`), diff de `emulated_controller.cpp`, `npad.cpp` e `uisettings.cpp` fiel ao fechamento `3d.3`, `qt_lint.py` (265 RTTI / 27 C5245, auto-teste passou), `docs_check.py --check`, `--commits` (6 commits) e `code_index.py --check` com 0 problemas; as 3 mutações (`3d-B1..B3`) constam derrubadas no relato. Discordo de: nada que bloqueie. Nota ao revisor: conferir a concorrência entre `TriggerOnChange` e `GetGameNpadButtons` no `ReturnToFrontendFilter` e o disparo da abertura do menu em `main_window.cpp` (unidades não compiladas no harness).


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.5 Parecer do diff sobre `3a07959` (revisor, 2026-11-26)

**Veredito:** bloqueado. [B] abertos: `3d-B1` a `3d-B4`. [Evidências e casos](history/desenho-tecnico-ui-temas-record.md#evidências-do-parecer-3d5).

- **[B] 3d-B1:** `GetGameNpadButtons` e `TriggerOnChange` entregam amostras sem ordenação ao mesmo
  filtro. Uma amostra velha soltou a guarda na sonda. O filtro também entregou B ainda apertado
  ao sair de um menu aberto com Plus. Home/Capture seguem crus em `ButtonPoller`. Fecha com
  publicação ordenada e guarda cobrindo abertura e saída no estado consumido pelo jogo e pelos
  serviços, inclusive troca de configuração e turbo.
- **[B] 3d-B2:** `main_window.cpp:961` mantém o roteador bloqueado pelo jogo com o menu aberto.
  `aboutToHide` (:3299) agenda retomada antes de Configurações ou Parar marcar a ação. Fecha com
  controle efetivo no menu e saída vinculada à ação, à sessão e à pausa corretas. Testar seleção
  real no menu, parada cancelada e pausa automática.
- **[B] 3d-B3:** `SetFilterVisible` (`game_list.cpp:187`) torna permanente a busca transitória,
  inclusive em composição sem busca. `SearchKeyboard::done` consulta uma vista capturada na
  abertura, que pode estar oculta. Fecha restaurando a visibilidade anterior, resolvendo a vista
  corrente ao fechar e verificando chamadas de boot no teste de teclado físico.
- **[B] 3d-B4:** o filtro guarda callback com `MainWindow*` após o fim da sessão e destruição da
  janela (`main_window.cpp:562,2309,3230`). Fecha com desarme e entrega segura de callback em voo
  durante fim de sessão e destruição, testados pelo ciclo de vida real.
- **[D] 3d-D1:** atalho vazio registrado. Ida e volta e conflito ainda pendem de teste pelo
  diálogo e pelos filtros ativos, inclusive depois de Aplicar.
- **Fora do diff:** nada.

**Rodou:** leitura do diff e de Qt 6.4.2, três observações em uma sonda do filtro e `git diff --check`.
**Não rodou:** validações de 3d.4 já registradas e build/controle real pendentes no Windows.

### Evidências do parecer 3d.8

Base de código `640f5a3`. Resultado das sondas com o cabeçalho real, sem executar as threads
do emulador. A integração dos caminhos descritos abaixo foi conferida por leitura.

- **3d-B1, versão e conteúdo:** `EmulatedController::SetButton`
  (`src/hid_core/frontend/emulated_controller.cpp:829–923`) modifica os campos crus antes do
  `fetch_add`. `GetGameNpadButtons` (:1815) carrega a sequência e lê os campos separadamente,
  e `TriggerOnChange` (:1889) faz outra captura. Um leitor pode guardar a máscara antiga com
  sequência N, e outro ler a máscara já modificada com a mesma sequência N antes do incremento.
  O acquire/release no contador não torna essas leituras e escritas um snapshot nem sincroniza o
  acesso ao conteúdo durante a atualização. No filtro (:105), duas máscaras com a mesma sequência
  passam. A sonda entregou Plus, armou a guarda, entregou a amostra mais antiga sem Plus com
  a mesma sequência, e confirmou desarme e novo disparo com Plus. O teste de 3d.7 só usa
  sequência estritamente menor para a amostra atrasada. Fecha quando cada versão corresponder a um
  estado coerente, incluindo conexão e os caminhos que atualizam bits NPad além de `SetButton`.
  `GetGameHomeButtons` e `GetGameCaptureButtons` (:1825–1836) ainda conferem `IsLocked`
  e leem os valores crus em operações separadas. A entrega a `ButtonPoller` deve observar a
  mesma política e publicação que NPad. Cobrir amostras concorrentes e retomada sem falso
  disparo ou fuga em NPad, Home e Capture.
- **3d-B2, parada e pausa:** `ShowFrontendReturnMenu` (`src/yuzu/main_window.cpp:3341`)
  reabre o popup depois de `OnStopGame` sempre que a sessão ainda existe e o estado é
  `InFrontendMenu`. Isso vale tanto para cancelamento quanto para confirmação: em
  `OnShutdownBegin` (:2263–2271) a sessão entra em encerramento assíncrono e volta a rodar
  para atender a saída. O estado do menu continua até `OnEmulationStopped` (:2319–2324),
  então o popup é reaberto durante o diálogo de encerramento. A proteção de pausa automática
  só foi aplicada a `OnAppFocusStateChanged`: `OnPrepareForSleep(false)` (:1863–1877) ainda
  pode chamar `OnStartGame` com `auto_paused` pendente e o menu aberto. Fecha com menu e
  ações de retomada indisponíveis após a confirmação, menu intacto no cancelamento e pausa
  preservada durante foco e suspensão. O caso de 3d.7 usa um `QMenu` próprio
  (`tools/qt-library-harness/theme.cpp:1710`) e confirma navegação, sem exercitar
  `ShowFrontendReturnMenu`, o encerramento ou a retomada automática.
- **3d-B3, fechado:** `ShowTransientSearch` e `HideTransientSearch`
  (`src/yuzu/game/game_list.cpp:192–207`) preservam a preferência da barra. O fechamento
  de `SearchKeyboard` (`src/yuzu/theme/search_keyboard.cpp:81`) consulta a vista corrente
  depois de restaurar a visibilidade. O teste de 3d.7 verifica B, Concluir, troca de vista
  e zero boot durante digitação, com um boot apenas na confirmação física explícita.
- **3d-B4, desarme entre sessões:** `ClearCallback` (`return_to_frontend_filter.h:49`)
  retira o callback, mas a combinação ainda ativa `locked` (:144–158). `OnEmulationStopped`
  instala nos filtros a geração seguinte (`main_window.cpp:2324–2331`). Se a combinação
  pressionada entre jogos entrar por `TriggerOnChange`, o filtro trava sem enfileirar menu.
  `BeginSession` mantém essa geração e `Configure` preserva a trava por considerá-la da
  mesma sessão, mesmo se a combinação já soltou. A sonda fez essa sequência e observou A
  suprimido após o boot simulado, com zero pedidos de menu. `InitializeHotkeys` também
  pode registrar de novo o callback em Idle (:1502). A entrega ao `MainWindow` agora tem
  guarda do receptor na UI. O teste de 3d.7 confirma que um callback removido não é chamado,
  mas aciona o filtro depois de remover o receptor, sem um callback realmente enfileirado
  antes do encerramento (`theme.cpp:1610–1636`). Fecha com interceptação inerte em Idle e
  teste pelo ciclo real de parar, apertar o atalho, abrir a sessão seguinte e destruir
  a janela com entrega em voo.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.6 Fechamento do parecer 3d.5 (planejador, 2026-11-26)

Os quatro `[B]` (`3d-B1` a `3d-B4`) conferidos e aceitos; `3d-D1` (ida e volta e conflito em Configurar atalhos após Aplicar) fica para o roteiro do Windows. Relato `3d.4` arquivado no registro. Delta em commits pequenos por item, seguindo também as [evidências de 3d.5](history/desenho-tecnico-ui-temas-record.md#evidências-do-parecer-3d5):

1. **`3d-B1` (publicação ordenada e guarda completa no filtro):** alimentar `ReturnToFrontendFilter` a partir de um único ponto ordenado (ou número de sequência/amostra monotônica), cobrindo também `Home`/`Capture` consumidos por `ButtonPoller` e garantindo que a guarda de soltura na retomada segure **todos** os botões ainda pressionados na saída (ex.: `B` ao sair de menu aberto com `Plus`), além de troca de configuração e turbo.
2. **`3d-B2` (roteador liberado no menu + saída vinculada à ação):** corrigir `env.game_owns_input` em `main_window.cpp:961` para retornar `false` em `InFrontendMenu`; não agendar retomada cega em `aboutToHide` antes de Configurações/Parar marcarem a ação — vincular a saída à ação escolhida, à sessão (`session_gen`) e à pausa correta (testar seleção real no menu, parada cancelada e pausa automática).
3. **`3d-B3` (busca transitória e vista corrente):** `open_search` com busca oculta/ausente restaura a visibilidade anterior ao fechar (sem deixar permanente); `SearchKeyboard::done` resolve a vista corrente na hora de fechar (não ponteiro capturado na abertura); teste de teclado físico verifica zero chamadas de boot.
4. **`3d-B4` (ciclo de vida do callback):** desarmar o callback do `ReturnToFrontendFilter` no fim da sessão e no destrutor de `MainWindow`, usando guarda segura (`QPointer`/token) para callback já em voo; testar no ciclo de vida real.

### 3d.7 Relato: delta 3d-B1..B4 (codador, 2026-11-26; `0bb862a..640f5a3`)

```text
Item: 3d (delta 3d-B1..B4). Commits: `0bb862a..640f5a3` (6 commits). Relato: `desenho-tecnico-ui-temas.md` 8 (3d.7).
Harnesses: `qt-library-harness`: 9 casos / 922 asserções (100%) e 9 casos / 936 asserções (150%), Qt 6.4.2 + `qt_lint`: 265 RTTI / 27 C5245, auto-teste passou.
Mutações: 4 de 4 derrubadas por asserção (3d-B1 amostra atrasada cai em `theme.cpp:1590`; 3d-B2 bloqueio no menu cai em `theme.cpp:1720`; 3d-B3 restauração da busca cai em `theme.cpp:1769`; 3d-B4 `ClearCallback` no-op cai em `theme.cpp:1623`).
msvc-check: `msvc-check: 10 file(s): 4 checked, 0 partial, 6 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)`.
Não compilou na nuvem: `main_window.cpp`, `main_window.h`, `emulated_controller.cpp`, `emulated_controller.h`, `button_poller.cpp` (`game_list.*`, `controller_router.*` e `search_keyboard.*` compilaram no `qt-library-harness`).
Só o Windows confirma: build MSVC completo; controle real no menu e após fechar por `B`/`Continuar`/`Parar`/Configurações; ida e volta e conflito em Configurar atalhos após Aplicar (`3d-D1`).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: guarda do callback via `QCoreApplication::instance()` + `std::shared_ptr<std::atomic<bool>>` + `QPointer<MainWindow>` para não tocar `MainWindow*` na thread de HID.
Parei por: fim da entrega.
```

**Leitura do planejador (2026-11-26).** Veredito: segue ao revisor. Conferi: 6 commits limpos (`0bb862a..640f5a3`), `qt_lint.py` (265 RTTI / 27 C5245, auto-teste ok), `docs_check.py --check`, `--commits` (7 commits) e `code_index.py --check` com 0 problemas; 4 mutações (`3d-B1..B4`) derrubadas no relato e guarda do callback fora do lock (`640f5a3`) + `QCoreApplication::instance()`/`QPointer<MainWindow>` (`d9dfec4`). Discordo de: nada que bloqueie.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.8 Parecer do delta sobre `640f5a3` (revisor, 2026-11-26)

**Veredito:** bloqueado. [B] abertos: `3d-B1`, `3d-B2` e `3d-B4`. `3d-B3` fechado.

- **[B] 3d-B1:** `GetGameNpadButtons` permite duas máscaras com a mesma versão. Fecha com publicação coerente e guarda testada nos consumidores.
- **[B] 3d-B2:** `ShowFrontendReturnMenu` reabre o menu após Parar confirmado. Fecha distinguindo confirmação de cancelamento e preservando a pausa, inclusive em `OnPrepareForSleep`.
- **[B] 3d-B4:** após `ClearCallback`, combinação entre sessões trava o NPad no boot seguinte, sem abrir menu. Fecha com filtro inerte fora da sessão e teste por dois boots.
- **Fora do diff:** nada.

[Evidências e critérios de fechamento](history/desenho-tecnico-ui-temas-record.md#evidências-do-parecer-3d8).

**Rodou:** leitura, duas sondas C++23 do filtro e `git diff --check`. **Não rodou:** validações de 3d.7, build MSVC e controle real (Windows).

### Evidências do parecer 3d.11

Base `9b64da9`. As sondas usaram o cabeçalho real e controlaram a ordem das chamadas, sem executar as threads do emulador. A integração da janela foi conferida por leitura.

- **3d-B1, ordenação:** `EmulatedController::TriggerOnChange`
  (`src/hid_core/frontend/emulated_controller.cpp:1885–1896`) lê NPad, Home, Capture e conexão
  antes de `PublishSample` adquirir o mutex (`return_to_frontend_filter.h:102–110`).
  O mutex serializa a atribuição de versões e o cache publicado, mas fica fora das leituras
  e das escritas dos campos de origem. Se um produtor captura a máscara antes de Plus ser
  apertado e atrasa a publicação, a máscara antiga pode ganhar uma versão maior que a da
  pressão. A sonda publicou Plus, armou a guarda e publicou a captura antiga. A guarda abriu
  e uma nova leitura de Plus disparou o segundo pedido. O teste de 3d.10 usa duas chamadas
  de `FilterButtons` com a mesma versão, enquanto `PublishSample` sempre atribui versões
  novas. Fecha quando captura, ordenação e publicação corresponderem à mesma atualização
  dos campos, com um caso de ordem inversa pela entrada de produção.
- **3d-B1, cobertura das escritas:** `ResetSystemButtons` e `DisableSystemButtons`
  (`emulated_controller.cpp:620–629`) zeram Home e Capture sem publicar. A janela chama
  `ResetSystemButtons` ao iniciar/parar ou gravar TAS (`src/yuzu/main_window.cpp:3912,3929`).
  Com o novo cache, `GetGameHomeButtons` e `GetGameCaptureButtons` podem continuar
  retornando o botão que essa operação acabou de zerar até outro evento publicar.
  Fecha quando essas escritas e desconexões passarem pelo mesmo contrato, com leitura
  subsequente de Home/Capture sem depender de outro evento físico.
- **3d-B2, foco durante parada:** Parar confirmado entra em `Stopping` e fecha o menu
  (`src/yuzu/main_window.cpp:2267`), e o retorno da suspensão agora exige `InGame`
  (:1875). A pausa automática do aplicativo ainda só exclui `InFrontendMenu` (:1583–1592).
  Com a opção ligada, perder foco durante a saída assíncrona pausa a emulação que
  `OnShutdownBegin` acabou de liberar para processar a saída (:2278). Ao recuperar o
  foco, `OnStartGame` pode ser chamado em `Stopping`. Fecha quando foco e suspensão
  preservarem a saída confirmada e só retomarem uma sessão apta. Cobrir perder/recuperar
  foco depois de confirmar Parar e preservar o menu se a parada for cancelada. O teste
  registrado em 3d.10 verifica a máquina pura, sem acionar esses handlers.
- **3d-B4, desarme e leitura:** `ClearCallback` e `SetSessionGeneration`
  (`src/hid_core/frontend/return_to_frontend_filter.h:50–63`) removem a trava e deixam
  `last_filtered` como estava. `ReadFiltered` (:114) devolve essa máscara sem consultar
  `armed`. Na sonda, a última amostra física continha Plus, A, Home e Capture. Depois de
  desarmar e avançar a geração, A, Home e Capture continuaram suprimidos em Idle e no boot
  simulado antes de nova publicação. O teste registrado primeiro injeta nova amostra em
  Idle, o que já repopula o cache. Fecha quando desarmar tornar a próxima leitura inerte
  sem esperar outro evento, incluindo a transição para o segundo boot.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.9 Fechamento do parecer 3d.8 (planejador, 2026-11-26; decisão do usuário)

`3d-B3` fechado. Por decisão do usuário, `3d-B1`, `3d-B2` e `3d-B4` entram num delta final curto (commits pequenos por item; [evidências de 3d.8](history/desenho-tecnico-ui-temas-record.md#evidências-do-parecer-3d8); `3d.6` e `3d.7` arquivadas):

1. **`3d-B1` (publicação coerente única):** em `EmulatedController`, publicar um snapshot atômico/sob mutex `{npad, home, capture, connected}` a cada atualização de bits (incluindo `SetButton`, desconexão e demais caminhos que alteram bits NPad/Home/Capture); `GetGameNpadButtons`, `GetGameHomeButtons` e `GetGameCaptureButtons` leem o mesmo snapshot filtrado (não mais campos crus + sequência solta), garantindo que duas máscaras diferentes nunca partilhem a mesma versão. Testar amostras concorrentes e retomada sem falso disparo ou fuga em NPad, Home e Capture.
2. **`3d-B2` (encerramento confirmado e suspensão):** marcar encerramento em andamento (`Stopping` / `stopping_session`) em `OnShutdownBegin` para que `ShowFrontendReturnMenu` **não** reabra o popup durante o encerramento confirmado (mantendo intacto no cancelamento) e bloqueie ações de retomada; proteger `OnPrepareForSleep(false)` contra chamar `OnStartGame` enquanto o menu estiver aberto. Cobrir no teste de `FrontendReturnMachine` (encerramento confirmado vs. cancelado e suspensão).
3. **`3d-B4` (filtro inerte fora de sessão + entrega em voo):** quando desarmado (`Idle` / após `ClearCallback`, e sem rearmar em `InitializeHotkeys` fora de sessão), `ReturnToFrontendFilter` é completamente inerte (nunca trava `locked` nem suprime botões), e `BeginSession` sempre limpa qualquer trava anterior. Testar ciclo completo de dois boots (parar → apertar atalho em Idle → iniciar 2ª sessão → botões funcionam) e destruição da janela com callback já enfileirado em voo.

### 3d.10 Relato: delta final de 3d (codador, 2026-11-26)

- **Commits:** `a23485a` (`3d-B1`), `ba92a45` (`3d-B4`), `174c1ee` (`3d-B2`), `9b64da9` (`qt-library-harness`), nesta ponta (`ui/temas-v1`).
- **O que mudou:** `ReturnToFrontendFilter::PublishSample`, `ReadFiltered` e `sample_seq <= last_sample_seq` em `return_to_frontend_filter.h` com leitura/publicação única sob mutex em `EmulatedController` (`3d-B1`); estado `armed` em `ReturnToFrontendFilter`, limpo em `ClearCallback`/`SetSessionGeneration` e protegido fora de sessão em `MainWindow` (`3d-B4`); `FrontendReturnState::Stopping` e `BeginStopping()` em `OnShutdownBegin`, além da guarda `State() == InGame` em `OnPrepareForSleep(false)` (`3d-B2`); testes em `ExerciseReturnToFrontendFilter` (`theme.cpp`).
- **Reaproveitado:** `ReturnToFrontendFilter`, `FrontendReturnMachine` e `ExerciseReturnToFrontendFilter`, sem estrutura paralela.
- **Rodou:** `CXX=/tmp/cxx-fmt10 sh tools/qt-library-harness/run.sh`: `qt_lint` (`265 files RTTI-clean, 27 files C5245-clean, self-test passed`), 100% `9 cases / 931 assertions passed`, 150% `9 cases / 945 assertions passed`; `sh tools/msvc-check/run.sh 66da156`: `5 file(s): 4 checked, 0 partial, 1 not checked (main_window.cpp), 0 failed; 0 finding(s)`.
- **Mutações:** `3d-B1` (`<=` -> `<` no código de `FilterButtons`) falhou em `theme.cpp:1591`; `3d-B2` (`BeginStopping()` sem efeito) falhou em `theme.cpp:1674`; `3d-B4` (`if (!armed)` -> `if (false)`) falhou em `theme.cpp:1638`. Todas revertidas.
- **Não rodou:** `main_window.cpp` no `msvc-check` (sem `QWidget` na nuvem), compilação completa de `emulated_controller.cpp` e teste com controle real.
- **Windows:** pendente build MSVC e validação com controle real (dois boots, encerramento confirmado/cancelado, suspensão).
- **Pendente:** revisão do diff de `a23485a..9b64da9`.

**Leitura do planejador (2026-11-26).** Veredito: segue ao revisor. Conferi: 4 commits limpos (`a23485a..9b64da9`), `qt_lint.py` (265 RTTI / 27 C5245, auto-teste ok), `docs_check.py --check`, `--commits` (5 commits) e `code_index.py --check` com 0 problemas; 3 mutações (`3d-B1`, `3d-B2`, `3d-B4`) derrubadas no relato (`3d.8` arquivada no registro). Discordo de: nada que bloqueie.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.11 Parecer do delta sobre `9b64da9` (revisor, 2026-11-26)

**Veredito:** bloqueado. [B] abertos: `3d-B1`, `3d-B2` e `3d-B4`.

- **[B] 3d-B1:** captura anterior ao mutex pode ganhar versão nova. Fecha com ordem na origem e resets publicados.
- **[B] 3d-B2:** foco ainda pausa e retoma em `Stopping`. Fecha com pausa e retomada subordinadas ao estado.
- **[B] 3d-B4:** desarme conserva máscara suprimida. Fecha com leitura inerte imediata, mesmo sem nova amostra.
- **Fora do diff:** nada.

[Evidências e critérios](history/desenho-tecnico-ui-temas-record.md#evidências-do-parecer-3d11).

**Rodou:** leitura, 2 sondas C++23 e `git diff --check`. **Não rodou:** validações de 3d.10 e build/controle real (Windows).


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.12 Relato: fechamento de 3d-B1, 3d-B2 e 3d-B4 (planejador com autorização do usuário, 2026-11-26; `4db8d9f..b8c067f`)

```text
Item: 3d (delta 3d-B1, 3d-B2, 3d-B4). Commits: `4db8d9f..b8c067f` (4 commits). Relato: `desenho-tecnico-ui-temas.md` 8 (3d.12).
Harnesses: `qt-library-harness` (Qt 6.4.2, fmt 12): 9 casos / 947 asserções (100%) e 9 casos / 961 asserções (150%) + `qt_lint`: 265 RTTI / 27 C5245, auto-teste passou.
Mutações: 3 de 3 derrubadas por asserção (3d-B4 sem sync/bypass em `ReadFiltered` cai em `r1`; 3d-B1 `sample_seq = 0` em `OrderedButtonPublisher::Update` cai em `ordered.IsLocked()`; 3d-B2 `ShouldAutoPause` com `!= InFrontendMenu` cai em `!m.ShouldAutoPause(true)`).
msvc-check: `msvc-check: 5 file(s): 4 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)` (incluiu `emulated_controller.{h,cpp}`).
Não compilou na nuvem: `main_window.cpp` (sem `QWidget` no `msvc-check`; build MSVC completo no Windows).
Só o Windows confirma: build MSVC completo; controle real no menu, parada confirmada/cancelada, foco/suspensão e dois boots.
Custo esperado: um mutex leve em atualizações de botão/conexão de `EmulatedController`; nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: `OrderedButtonPublisher` em `return_to_frontend_filter.h` serializa mutação + captura + versão na origem (`SetButton`, `SetStick`, `SetTrigger`, `Connect`, `Disconnect`, `DisableSystemButtons`, `ResetSystemButtons`, `DisableConfiguration`); `PublishSample` agora é de trava única; `ShouldAutoPause`/`ShouldAutoResume`/`AllowsPauseToggle` em `FrontendReturnMachine` usados por `OnAppFocusStateChanged`, `OnPrepareForSleep` e `OnPauseContinueGame`; `ClearCallback`/`SetSessionGeneration`/`Configure` (nova sessão) sincronizam `last_filtered` e `ReadFiltered` devolve bruto quando `!armed`.
Parei por: fim da entrega (`3d.9` e `3d.10` arquivadas no registro).
```


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.13 Parecer do delta sobre `b8c067f` (revisor, 2026-11-27)

**Veredito:** bloqueado. [B] abertos: `3d-B1` e `3d-B4`. `3d-B2` fechado.

- **[B] 3d-B1 (tardio):** `NPad::RequestPadStateUpdate` (`src/hid_core/resources/npad/npad.cpp:427–429`)
  ainda chama `OnDisconnected` no filtro com base numa leitura de conexão anterior. Se a origem
  reconecta entre a leitura e a limpeza, o consumidor pode apagar a máscara e a guarda da
  publicação nova sem passar pela ordenação. A sonda publicou A conectado e aplicou a limpeza
  atrasada. A leitura seguinte perdeu A. Os resets de Home/Capture já passam por
  `OrderedButtonPublisher` (`emulated_controller.cpp:624–640`). Fecha quando a desconexão no
  consumidor respeitar a ordem da origem, com caso de reconexão entre observação e limpeza.
- **[B] 3d-B4:** `ButtonSnapshot` (`return_to_frontend_filter.h:38`) tem versão de amostra, mas
  sem identidade da sessão. `Update` e `Publish` são operações separadas (:293–304).
  `ClearCallback` e `SetSessionGeneration` restauram a máscara imediatamente (:59–74), mas uma
  combinação capturada antes de parar pode ser publicada depois de rearmar no segundo boot,
  antes de outra amostra. A sonda capturou Plus na geração 21 e confirmou que a publicação
  tardia pede menu na geração 22. A checagem na fila da UI recebe essa geração nova.
  Fecha quando amostras anteriores ao rearme preservarem os botões físicos sem disparar a ação
  da nova sessão, com teste de publicação em voo além do callback já enfileirado.
- **3d-B2 fechado.** Foco, suspensão e pausa manual consultam `FrontendReturnMachine`
  (`main_window.cpp:1583,1870,3233`). O caso de `Stopping` cobre os três predicados
  (`tools/qt-library-harness/theme.cpp`, `ExerciseReturnToFrontendFilter`, execução em 3d.12).
- **Fora do diff:** a chamada do consumidor registrada em `3d-B1` pertence à entrega 3d.

**Rodou:** leitura de `4db8d9f^..b8c067f`, duas sondas C++23 com o filtro real e `git diff --check`.
As sondas controlaram a ordem das chamadas. **Não rodou:** validações de 3d.12 já registradas
e build/controle real no Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.14 Relato: fechamento de 3d-B1 (npad.cpp) e 3d-B4 (ArmEpoch) (planejador com autorização do usuário, 2026-11-27; `a785ddd..c28b85f`)

```text
Item: 3d (delta 3d-B1 e 3d-B4). Commits: `a785ddd..c28b85f` (3 commits). Relato: `desenho-tecnico-ui-temas.md` 8 (3d.14).
Harnesses: `qt-library-harness` (Qt 6.4.2, fmt 12): 9 casos / 956 asserções (100%) e 9 casos / 970 asserções (150%) + `qt_lint`: 265 RTTI / 27 C5245, auto-teste passou.
Mutações: 3d-B4 (`can_trigger = true`) derrubada por asserção (`pub.Publish(ordered, snap_gen21_plus).npad.raw == Plus`), revertida; 3d-B1 é remoção da chamada fora de ordem `OnDisconnected()` em `npad.cpp:428` (a sonda do parecer 3d.13 era justamente a mutação que limpava `A`).
msvc-check: `msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)` (`npad.cpp`, `return_to_frontend_filter.h`, `emulated_controller.cpp`).
Não compilou na nuvem: nenhum dos 3 arquivos no `msvc-check`; build MSVC completo no Windows.
Só o Windows confirma: build MSVC completo e controle real (reconexão e dois boots).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: `ArmEpoch` monotônico em `ReturnToFrontendFilter` (incrementado em `Configure` quando muda sessão ou passa de `!armed` para `armed`; `0` quando `!armed`) gravado no `ButtonSnapshot` em `CurrentButtonSnapshotLocked()`; amostras pré-rearme preservam os botões físicos sem disparar a nova sessão (`3d.12` arquivada no registro).
Parei por: fim da entrega.
```

### 3d.15 Parecer do delta sobre `c28b85f` (revisor, 2026-11-27)

**Veredito:** bloqueado. [B] abertos: `3d-B1` e `3d-B4`.

- **[B] 3d-B1:** o consumidor ainda pode converter uma observação antiga em desconexão nova.
  Em `src/hid_core/resources/npad/npad.cpp:427–429`, o ramo continua chamando `DisconnectNpad`,
  que chama `controller.device->Disconnect()` (:864). Se o dispositivo reconecta após o teste
  do ramo, `EmulatedController::Disconnect` (`emulated_controller.cpp:1720`) grava
  `is_connected = false` e publica uma versão **posterior** à reconexão. Na sonda C++23, essa
  ordem apagou A da leitura. O caso de 3d.14 reapresenta uma amostra já numerada antes da
  reconexão, que o filtro recusa corretamente. Fecha quando a atualização do NPad baseada
  numa desconexão antiga preservar a reconexão, inclusive os botões e a guarda. O teste
  precisa intercalar a reconexão entre a observação do consumidor e sua ação.
- **[B] 3d-B4:** a época pode ser lida depois do rearme para uma mutação já feita na sessão
  anterior. `SetButton` atualiza o bit antes de chamar `CurrentButtonSnapshotLocked`
  (`emulated_controller.cpp:849–940`), onde lê `ArmEpoch()` (:1924). O mutex da origem em
  `OrderedButtonPublisher::Update` (`return_to_frontend_filter.h:309`) não serializa essa
  mutação com `Configure` (:53). A sonda com duas threads suspendeu o produtor após
  gravar Plus e antes de ler a época. Após rearme, o produtor publicou com a época nova,
  travou a entrada e pediu menu na geração 22. O caso de 3d.14 já termina de montar o
  snapshot antes do rearme. Fecha quando a ordem entre a atualização física e o rearme
  definir a sessão da amostra, mantendo a leitura física e impedindo a ação da sessão
  seguinte. Cobrir rearme nessa janela e manter o controle com uma pressão nova.
- **Fora do diff:** `DisconnectNpad` (:864) é o caminho indireto do bloqueio `3d-B1`.

**Rodou:** leitura da faixa `a785ddd^..c28b85f` e do relato 3d.14, duas sondas C++23 com o
filtro e o publicador reais, e `git diff --check`. As sondas controlaram a ordem das
chamadas sem executar NPad nem a janela do emulador.
**Não rodou:** validações já registradas em 3d.14, build MSVC e controle real no Windows.

### Evidências do parecer 4a.5

Base `5dc61cf`. Foram executados os 22 casos existentes de `schema_check.py`, que tinham ficado
pendentes, e duas sondas no leitor C++20 com nlohmann/json 3.11.3 e sanitizadores de comportamento
indefinido e conversão de ponto flutuante. Os caminhos Qt abaixo foram conferidos por leitura.

- **[B] 4a-B1:** `ReadLayer` (`src/yuzu/theme/manifest.cpp:786–797,851–868`) aceita um
  carrossel com dois grupos, um cuja escolha troca `view` para `tree` e outro cuja escolha
  define `tilt`. As escolhas são válidas isoladamente. Na sonda, selecionar as duas fez
  `ResolveLayout` lançar `Error` em `$.layout.tilt`. `ThemeHost::Apply` e `OnResized`
  chamam o resolvedor sem converter essa falha em diagnóstico e preservação da composição.
  Há outra perda no mesmo caminho: `RecordStylePackageSources` grava recursos de opção em
  chaves `package:<caminho>`, mas `LoadIcons` e `files_of` (`theme_host.cpp:252,439`)
  consultam chaves do estilo base. Uma opção pode selecionar um ícone diferente e validar
  seu arquivo, mas a janela ainda usa o arquivo base ou deixa o ícone vazio. Fecha quando
  a combinação efetiva inválida retornar erro com contexto antes da troca e o recurso
  validado da opção escolhida for o que chega ao widget. Cobrir a combinação dos dois
  grupos e uma escolha fora do padrão com ícone próprio.
- **[B] 4a-B2:** `MainWindow::ApplyTheme` (`main_window.cpp:1054`) e `ThemeHost::OnResized`
  (`theme_host.cpp:205–230`) passam o mesmo tamanho às duas camadas. Uma biblioteca alocada
  numa coluna estreita pode continuar na faixa larga da janela. `ShowFilterMenu` (:107–120)
  ainda usa a sobrecarga de largura que constrói um quadrado, podendo selecionar breakpoint
  de aspecto diferente ao trocar a variante sem redimensionar. Fecha quando cada entrada
  normal consulta tamanho real da camada, inclusive menu e reaplicação. Cobrir biblioteca
  estreita dentro de janela larga, altura que cruza apenas a faixa interna e troca de
  variante em janela não quadrada.
- **[B] 4a-B3:** `ReadSizePair` (`manifest.cpp:127–145`) estreita para `int` antes do
  clamp. A sonda leu `minSize: [4294967296,0]` como zero sem aviso. `ClampedNumber`
  (:72–85) converte o valor original, já em `double`, para `long long` ao montar o aviso
  de inteiro. `radius: 18446744073709551615` acusou conversão fora da faixa no sanitizador
  e registrou um número negativo. As opções em :790 e :818 também chamam validadores sem
  coletor de avisos. Fecha com clamp antes do estreitamento, valor lido fiel no log e
  avisos para escolhas fora do padrão. Cobrir os dois inteiros e um clamp em opção.
- **[B] 4a-B4:** `OnReloadTheme` (`main_window.cpp:1071`) usa a mesma recuperação de abertura.
  Ao invalidar o pacote ativo no disco, `SetPackages` troca o catálogo e
  `ApplyWithLayerRecovery` pode aplicar Clássico, embora 4.0e exija preservar a composição
  numa troca inválida. `warning_counts` fica no catálogo local e só os avisos individuais
  chegam ao log. Na mídia, `ValidatePackageSources` (`package.cpp:348`) valida cabeçalho,
  então um arquivo `package:` com dimensões legíveis e pixels corrompidos pode ser aceito.
  `MediaProvider` (:450–459) trata a falha posterior como mídia opcional. Fecha com
  recarga transacional, recuperação por camada só na abertura, falha do recurso obrigatório
  chegando à carga e contagem consultável por Aparência. Cobrir recarga inválida com tema
  ativo, os dois fallbacks de abertura e imagem obrigatória com cabeçalho válido e decode
  inválido.
- **[B] 4a-B5:** `MediaProvider::Request` (`media_provider.cpp:379–414`) só avança
  `latest_seq_by_slot` no caminho assíncrono. Se A está pendente e B para o mesmo
  receptor/slot retorna vazio ou do cache, `OnTaskFinished` (:501–509) ainda aceita A,
  que sobrescreve B. A chave inclui dimensão física, mas `QPixmap::fromImage` (:398,518)
  publica com DPR padrão porque a imagem não recebe o DPR solicitado. Fecha quando toda
  resposta imediata invalidar a anterior e o resultado carregar a escala lógica correta.
  Testar cache hit e cadeia vazia seguidos de conclusão antiga, com 150% e o mesmo slot.
- **[B] 4a-B6:** `DecodeWithReader` (`media_provider.cpp:83–98`) calcula o intermediário
  de `cover` antes do recorte. Uma fonte PNG 4096×1 e saída 2048×2048 resultam em escala
  para 8388608×2048. Qt 6.4.2 aplica a escala no handler PNG e só depois copia o recorte,
  pois PNG não suporta `ScaledClipRect`. O teto da saída e o LRU não limitam esse
  intermediário. O pedido também pode entrar na fila com bytes acima de 16 MiB antes de
  `DecodeBytesBounded` recusar o tamanho. Fecha com limites aplicados antes de escalar,
  alocar e enfileirar. Cobrir PNG extremo e entrada grande com dois workers e fila cheia.
  [Qt PNG](https://github.com/qt/qtbase/blob/v6.4.2/src/gui/image/qpnghandler.cpp#L700)
  [Qt ImageReader](https://github.com/qt/qtbase/blob/v6.4.2/src/gui/image/qimagereader.cpp#L1254)
- **[B] 4a-B7:** `GameListItemPath::data(DecorationRole)`
  (`src/qt_common/game_list/game_list_p.h:152–196`) decodifica na chamada do modelo, no
  caminho de pintura, e mantém um pixmap por item fora do teto do provedor. Nenhum
  consumidor de produção instancia `MediaProvider`. `GameListModel::AddFavorite`
  (`model.cpp:121–137`) usa `clone()`; `GameListItemPath` herda o clone que retorna
  `QStandardItem` e perde o método que agora fornece o ícone. O pixmap antes era um papel
  armazenado e era copiado. Fecha com o fluxo legado alimentado pelo provedor, atualização
  do ícone nos favoritos e zero decodificação na vista textual. Cobrir favorito com ícone,
  duas cópias, ID zero e mídia acima de 64 px a 150% com cache de disco desligado.
  [Qt QStandardItem](https://github.com/qt/qtbase/blob/v6.4.2/src/gui/itemmodels/qstandarditemmodel.cpp#L2012)
- **[D] 4a-D1:** `MediaProvider` (:461–463) extrai acento da primeira fonte decodificada,
  inclusive `icon`. Para `accentFrom: "cover"` sem capa, preservar `style.accent` e testar
  capa ausente com ícone válido.
- **[D] 4a-D2:** largura zero de `fade` ou `fog` vira faixa de um pixel (:180). O parser
  usa `#RRGGBBAA` e `ParseHexColor` (:62) entrega a string ao Qt, que interpreta oito dígitos
  como `#AARRGGBB`. Fixar a semântica de zero e conferir um efeito com cor e alfa distintos.

<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4a.4 Relato: manifesto 4.0, política 4.0e e provedor de mídia (codador, 2026-11-27)

- **Commits:** `8654174` (`4a-B1`/`4a-B2` + `theme-v1.schema.json`), `9ff07dc` (`4.0e` + recuperação por camada + catálogo), `e565ff1` (`4a-B7` origem codificada/`DecorationRole` lazy), `e6bb59c` (`MediaProvider` `4a-B5`/`4a-B6`/`4a-D1`), `ad1fe38`, `313866f`, `0330a61`, `5dc61cf` (testes e ajustes), nesta ponta (`ui/temas-v1`).
- **O que mudou:** `Layer::options` com `nlohmann::ordered_json`, validação de conflito em `patches`/`style`, composição em `ResolveLayout`/`ResolveLayerStyle`, `ThemeChoice::ui_options`/`library_options` e `Breakpoint` com `minAspect`/`maxAspect` + `QSize` em `ThemeHost` (`4a-B1`/`4a-B2`); `ParsedManifest` com `Warning` de clamps `4.0e`, `Catalog::warnings`/`warning_counts` e `ThemeHost::ApplyWithLayerRecovery` (`4a-B3`/`4a-B4`); `LibraryMetadata::description`/`icon_path` sem decodificação na varredura e `GameListItemPath` com `DescriptionRole`/`IconSourceRole` e `DecorationRole` lazy (`4a-B7`); `DesktopTheme::MediaProvider` com `QThreadPool(2)`, fila `≤ 64`, entrada `≤ 4096×4096`/`16 MiB`, saída `≤ 2048×2048`, LRU `≤ 64 MiB`, efeitos estáticos e contraste `accentFrom` `≥ 4.5:1` (`4a-B5`/`4a-B6`/`4a-D1`).
- **Reaproveitado:** `ParseManifest`, `ThemeChoice`, `ThemeHost`, `BuildCatalog`, `LibraryMetadata` e `GameListItemPath`, sem caminho paralelo.
- **Rodou:** `sh tools/theme-manifest-harness/run.sh`: `158 assertions passed`, `path_lint: 31 files clean, self-test passed` (schema não checado por falta de `jsonschema` na nuvem); `CXX=/tmp/cxx-fmt10 sh tools/qt-library-harness/run.sh`: `qt_lint` (`267 files RTTI-clean, 28 files C5245-clean, self-test passed`), 100% `9 cases / 1026 assertions passed`, 150% `9 cases / 1040 assertions passed`; `sh tools/msvc-check/run.sh 775d7b8`: `17 file(s): 8 checked, 0 partial, 9 not checked, 0 failed; 0 finding(s)`.
- **Mutações:** `4a-B1` (conflito de `style`) falhou em `manifest.cpp`; `4a-B2` (desempate por `span`) falhou em `manifest.cpp`; `4a-B3` (`minSize` > `maxSize`) falhou em `manifest.cpp`; `4a-B4` (recuperação de `library`) falhou em `theme.cpp:2020`; `4a-B5` (entrega superssedida) falhou em `theme.cpp:2178`; `4a-B6` (avanço na cadeia após falha) falhou em `theme.cpp:2096`; `4a-B7` (`size == 0` em `DecorationRole`) falhou em `theme.cpp:2041`; `4a-D1` (limiar `4.5:1`) falhou em `theme.cpp:2123`. Todas revertidas.
- **Não rodou:** os 9 arquivos Qt no `msvc-check` (sem headers Qt do ambiente no checker), compilação completa do alvo `yuzu`, `schema_check.py` com `jsonschema` e teste visual com jogos reais.
- **Windows:** pendente build MSVC e validação da biblioteca/mídia em tempo de execução.
- **Pendente:** revisão do diff de `8654174..5dc61cf`.

**Leitura do planejador (2026-11-27).** Veredito: segue ao revisor. Conferi: 8 commits separados e limpos (`8654174..5dc61cf`), `theme-manifest-harness` rodado aqui (158 asserções + `path_lint` 31 arquivos), `qt_lint.py` (267 RTTI / 28 C5245, auto-teste ok), `docs_check.py --check`, `--commits` (9 commits) e `code_index.py --check` com 0 problemas; todas as 8 mutações (`4a-B1..B7`, `4a-D1`) constam derrubadas no relato. Discordo de: nada que bloqueie.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4a.5 Parecer do diff sobre `5dc61cf` (revisor, 2026-11-27)

**Veredito:** bloqueado. [B] abertos: `4a-B1` a `4a-B7`.

- **[B] 4a-B1:** combinação aceita lança no resolvedor.
- **[B] 4a-B2:** tamanho da janela substitui o da biblioteca.
- **[B] 4a-B3:** aviso de clamp causa conversão indefinida.
- **[B] 4a-B4:** recarga inválida substitui o tema ativo.
- **[B] 4a-B5:** resposta antiga sobrescreve cache hit novo.
- **[B] 4a-B6:** cover pode alocar antes do recorte além do teto.
- **[B] 4a-B7:** ícone legado tem decode síncrono e some nos favoritos.
- **[D] 4a-D1/D2:** acento sem capa e efeitos de imagem.
- **Fora do diff:** nada.

[Evidências e critérios de fechamento](history/desenho-tecnico-ui-temas-record.md#evidências-do-parecer-4a5).

**Rodou:** leitura, 22 casos de esquema e 2 sondas C++. **Não rodou:** validações de 4a.4 e Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.16 Encerramento de 3d (planejador, 2026-11-27; decisão do usuário)

Entrega **3d encerrada** na nuvem (`afee0ce..c28b85f`, `qt-library-harness` 9/956 e 9/970, `msvc-check` 0 achados; `3d-B2` e `3d-B3` fechados pelo revisor; `3d.4` a `3d.15` arquivados no registro). Os dois resíduos de `3d.15` ficam como **limitações declaradas** (regra das duas rodadas / resíduo teórico, `plan.md` 4): (1) janela de reconexão entre o teste de `IsConnected()` e `DisconnectNpad` (`npad.cpp:864`, código herdado do yuzu/Eden, fora do diff); (2) janela de nanossegundos entre gravar o bit em `SetButton` e ler `ArmEpoch()` antes do rearme de uma segunda sessão. Falta o build MSVC e validação com controle real no Windows (`windows-pending.md`, inclusive `3d-D1`).


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4a.3 Desenho fechado: manifesto 4.0, política 4.0e e provedor de mídia (planejador, 2026-11-25)

Substitui `4a.1` (arquivado). Todos os `[B]` conferidos no código e aceitos; `4a-D1` aceita. Classe: **contrato**.

1. **Opções ordenadas e validação efetiva (`4a-B1`; `manifest.cpp:17, 450`):**
   - `Layer::options` é `std::vector<OptionGroup>` lido com `nlohmann::ordered_json` (preserva ordem do JSON); cada grupo tem `id`, `default_choice` explícito (ou primeira escolha) e `std::vector<OptionChoice>` (`id`, `patches`, `std::optional<Style>`).
   - Escolha salva ausente/obsoleta em `ThemeChoice` (`ui_options`, `library_options`, retrocompatível com JSON v1) cai no `default_choice` com linha de log, sem recusar o pacote.
   - Conflito entre grupos recusa com `Error` (citando os dois caminhos JSON) tanto em `(target, property)` de `patches` quanto na mesma chave de `style`.
   - Validação cobre cada escolha isolada sobre a base, a composição efetiva resultante (variante + opções) antes de qualquer troca (alvo ausente em variante que substituiu `layout` é `Error`) e registra em `package_sources` todo `package:` usado inclusive por escolhas fora do padrão.
2. **Breakpoints por largura e proporção (`4a-B2`; `manifest.cpp:493`, `ThemeHost`):**
   - `LayoutSet` troca `std::map<int, Node> narrow` por `std::vector<Breakpoint>` (`max_width`, `min_aspect`, `max_aspect` inclusivos; `aspect = width / max(height, 1)`).
   - Desempate entre casamentos: (1) menor `max_width` (infinito se ausente); (2) menor intervalo `max_aspect - min_aspect`; (3) primeiro declarado.
   - `ResolveLayout` recebe `(layer, variant, selected_options, width, height)` na ordem `base → variante → grupos → breakpoint → acessibilidade` e devolve `{const Node*, std::string resolution_key}`. `ThemeHost` recebe `QSize` por camada e só reconstrói quando `resolution_key` muda (cruzamento só por altura reconstrói; arraste na mesma faixa não).
3. **Faixas fechadas da política `4.0e` (`4a-B3`; `manifest.cpp:155-160`):**
   - `ParseManifest` retorna `{Manifest, std::vector<Warning>}` (ou `Error`); `Warning` traz `json_path`, `raw_value`, `used_value`, `message`.
   - Clamps representáveis: `neighborScale` `[0.05, 1.0]`, `overlap` `[0.0, 0.95]`, `visibleNeighbors` `[0, 12]`, `tilt`/`tiltStep` `[-45, 45]`, `icon.size` `[16, 64]`, `radius`/`focusGlow` `[0, 64]`, `dim` `[0, 1]`, `fade.width`/`fog.width` `[0, 512]`. `minSize`/`maxSize` por eixo (`0` = sem limite; negativos viram `0`; `max > 0 && min > max` faz `min = max`, com `Warning`). Erros estruturais continuam recusando com `Error`. `theme-v1.schema.json` acompanha.
4. **Origem de recurso, recuperação por camada e avisos (`4a-B4`; `package.cpp`, `main_window.cpp:1018`):**
   - `package:<caminho>` ausente, fora da raiz ou ilegível continua recusando o pacote inteiro em `LoadPackage`. Só mídia opcional do jogo (`cover`, `screenshot`, `logo` em `media/<ID>/`) avança na cadeia `sources` (com log se arquivo existente falhar ao decodificar).
   - Na abertura (`MainWindow::ApplyTheme`), falha num pacote recupera **só a camada afetada** para `classic` embutido; se `classic` falhar, cai na `GameList` direta com `LOG_ERROR`. `CatalogEntry` guarda os `Warning` e a contagem por arquivo para log e Aparência.
5. **Identidade, limites e `MediaProvider` (`4a-B5`, `4a-B6`, `4a-D1`; `image.h`, `package.cpp:348`):**
   - Chave de cache: `{source_id_or_path, mtime_and_size, phys_w, phys_h, fit, effects_hash, wants_accent}`. Entrega checa receptor vivo (`QPointer`), `generation` e maior `request_seq` do `(receiver, slot_id)`; `CancelAll()`/`Suspend()` incrementa `generation`.
   - Limites: leitura por `QImageReader` (decodificador só pela extensão `.png`/`.jpg`/`.jpeg`; `package:` só via caminho canônico do índice) com entrada `≤ 4096×4096` e `≤ 16 MiB`, saída `≤ 2048×2048` (usando `setScaledSize`/`setScaledClipRect` em `cover`), `QThreadPool` com `maxThreadCount = 2`, fila `≤ 64` (descarta mais antigos com contador) e cache LRU `≤ 64 MiB`. `QPixmap` só na thread da UI.
   - `accentFrom: "cover"` (`4a-D1`): extrai cor dominante uma vez na decodificação e exige contraste WCAG AA `≥ 4.5:1` contra o texto (ou escolhe branco/preto de maior contraste); sem capa ou sem contraste, usa `style.accent`.
6. **Origem codificada sem miniatura prematura (`4a-B7`; `worker.cpp:219`, `game_list_p.h:117`):**
   - `LibraryMetadata` passa a transportar `QString description` e `QString icon_path` (sem decodificar `QImage` na varredura; precedência cópia > ID).
   - `GameListItemPath` guarda `DescriptionRole` e `IconSourceRole` (caminho customizado ou bytes codificados originais `QByteArray` do loader/cache) sem criar `QPixmap` no construtor; `DecorationRole` atende consumidores legados sob demanda (lazy) via provedor. Coleção textual / `game_icon_size == 0` faz **zero** decodificações.
7. **Testes (`theme-manifest-harness` e `qt-library-harness`):** cobrir todos os critérios de `4a-B1..B7` e `4a-D1` (fixture `vitrine`, `options` com conflito em `style` e alvo ausente em variante, breakpoint por altura, clamps representáveis, recuperação de camada + `classic` inválido, duas respostas invertidas, arte gigante/fora da raiz, zero decodificações na coleção textual e arte `> 64 px` a 150% com cache desligado/duas cópias/ID zero, contraste `accentFrom`). Mutações caem.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4a.6 Fechamento do parecer 4a.5 (planejador, 2026-11-27)

O desenho de base 4a.3 está no [registro](history/desenho-tecnico-ui-temas-record.md).

Todos os `[B]` (`4a-B1` a `4a-B7`) e as duas `[D]` (`4a-D1` e `4a-D2`) conferidos e aceitos; `4a.4` arquivada no registro. Delta em commits pequenos por item, seguindo as [evidências de 4a.5](history/desenho-tecnico-ui-temas-record.md#evidências-do-parecer-4a5):

1. **`4a-B1`:** `ResolveLayout` nunca lança sem tratamento em `ThemeHost::Apply`/`OnResized` — erro de combinação efetiva (ex.: `view: tree` + `tilt`) retorna diagnóstico e preserva composição anterior; `LoadIcons`/`files_of` usam o estilo resolvido com as opções ativas (cobrindo ícone fora do padrão).
2. **`4a-B2`:** cada camada usa seu próprio tamanho real (`QSize` da janela para UI, `QSize` do host da biblioteca para `library`), inclusive em `MainWindow::ApplyTheme`, `ThemeHost::OnResized` e `ShowFilterMenu` (sem overload quadrado).
3. **`4a-B3`:** em `ReadSizePair`/`ClampedNumber`, fazer clamp antes de estreitar para `int`/`long long` (sem UB em `4294967296` ou `uint64_max`), registrar valor lido fiel no `Warning` e passar o coletor de avisos também na validação das opções.
4. **`4a-B4`:** `OnReloadTheme` é transacional (recarga inválida preserva o catálogo e o tema ativo; recuperação por camada fica só na abertura); expor `warning_counts` do catálogo para Aparência; `ValidatePackageSources` valida decodificação real de `package:` (não só cabeçalho).
5. **`4a-B5`:** `MediaProvider::Request` avança `latest_seq_by_slot` também em cache hit e cadeia vazia (invalidando pendentes antigos), e aplica `setDevicePixelRatio(dpr)` na imagem/pixmap devolvidos.
6. **`4a-B6`:** em `MediaProvider`, recusar bytes `> 16 MiB` antes de enfileirar; em `cover`, limitar o intermediário antes de escalar/recortar (sem escala de 8 milhões de pixels em PNG 4096×1).
7. **`4a-B7`:** `GameListItemPath::clone()` preserva tipo/papéis nos Favoritos; alimentar o fluxo legado de ícones pelo `MediaProvider` (sem decode síncrono fora do teto na pintura), mantendo zero decodificações na vista textual.
8. **`4a-D1`/`4a-D2`:** `accentFrom: "cover"` extrai só da fonte `cover` (sem capa, preserva `style.accent`); `fade`/`fog` com `width == 0` é no-op; `ParseHexColor` interpreta `#RRGGBBAA` corretamente (não `#AARRGGBB` do Qt).

### 4a.7 Relato: delta 4a (codador, 2026-11-27)

- **Estado:** entregue para revisão.
- **Commits:** `55a2ec7` (`4a-B1`/`B2`), `d3b3a91` (`4a-B3`), `3b22f88` (`4a-B4`), `51c0b7c` (`4a-B5`/`B6`/`D1`/`D2`), `266cc80` (`4a-B7`), `6dee382` e `678b75f` (testes e ajuste de link).
- **O que mudou:** `ResolveLayout` captura erros de composição de opções em `ResolvedLayout::error` e `ResolveLayerStyleWithKeys` resolve chaves de recursos de opções ativas (`4a-B1`); `ThemeHost` remove overloads quadrados, instala filtro de resize na biblioteca e usa `CurrentUiSize`/`CurrentLibrarySize` (`4a-B2`); `ClampedNumber`/`ReadSizePair` lêem 64 bits antes de estreitar e coletam avisos em opções (`4a-B3`); `LoadPackage`/`BuildCatalog` validam decodificação real via `ImageDecodeValidator`, `ThemeHost` guarda `warning_counts` e `OnReloadTheme` usa `ReloadTransactional` (`4a-B4`); `MediaProvider` avança `latest_seq_by_slot` antes de cache hit/cadeia vazia, aplica `setDevicePixelRatio`, recusa `> 16 MiB` antes da fila e limita escala/recorte de `Fit::Cover` extremo (`4a-B5`/`B6`), extrai acento só de `cover` (`4a-D1`), trata `width <= 0` como no-op e lê `#RRGGBBAA` (`4a-D2`); `GameListItemPath::clone()` preserva papéis nos Favoritos e `GameList::ScheduleLegacyIcons` decodifica ícones legados via `MediaProvider`, sem decode síncrono em `data(Qt::DecorationRole)` (`4a-B7`).
- **Verificação:** `theme-manifest-harness` 164 asserções + `path_lint` 31 arquivos limpos; `qt-library-harness` 9 casos / 1047 asserções (100%) e 1061 (150%) + `qt_lint` 267 RTTI / 28 C5245; 9 mutações (`4a-B1..B7`, `4a-D1`, `4a-D2`) caíram; `msvc-check` contra `f99b089`: 0 achados (14 arquivos: 6 verificados, 8 Qt não verificados); `docs_check` e `code_index`.
- **Pendente:** `schema_check` (sem `python3 jsonschema` na nuvem), build MSVC e validação visual/real no Windows.

**Leitura do planejador (2026-11-27).** Veredito: segue ao revisor. Conferi: 7 commits limpos por item (`55a2ec7..678b75f`), `theme-manifest-harness` rodado aqui (164 asserções + `path_lint` 31), `qt_lint.py` (267/28), `docs_check` (8 commits) e `code_index` com 0 problemas; 9 mutações (`4a-B1..B7`, `4a-D1`, `4a-D2`) derrubadas no relato. Discordo de: nada que bloqueie.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4a.8 Parecer do delta sobre `678b75f` (revisor, 2026-11-27)

**Veredito:** bloqueado. [B] abertos: `4a-B1`, `4a-B3`, `4a-B4`, `4a-B5` e `4a-B7`.
`4a-B2` e `4a-B6` fechados. `4a-D1` e `4a-D2` incorporadas.

- **[B] 4a-B1:** as ações de `ThemeHost::ShowFilterMenu` (`theme_host.cpp:108–121`) descartam
  `ApplyProblem`. A sonda confirmou um carrossel válido com a opção `tilt` ativa e
  erro ao mudar para a variante `tree`. A composição fica intacta e o erro fica sem
  diagnóstico no menu. As chaves de ícone agora seguem a opção efetiva.
  Fecha quando a troca pelo menu informar o erro e preservar a composição.
- **[B] 4a-B3:** `ResolveLayout` chama `BuildLayoutSet` sem coletor de avisos
  (`manifest.cpp:1082`). Na sonda, com mínimo base 120, uma opção elevou o mínimo a 200
  e outra fixou o máximo em 150. Cada opção é válida sozinha. Juntas produziram mínimo
  150, zero avisos na carga e zero diagnósticos na resolução. As conversões inteiras
  e os avisos de opções isoladas foram corrigidos. Fecha quando o clamp composto
  informar valores lido e usado e o caminho da configuração, sem duplicar por resize.
- **[B] 4a-B4:** `ValidateImageFile` (`package.cpp:229–253`) retorna pelo cabeçalho
  em `.svg` antes do validador real. `ValidatePackageSources` aceita esse resultado
  (:377), mas `DecodeFileBounded` (`media_provider.cpp:160–168`) recusa SVG. Um
  `package:arte.svg` pode entrar no catálogo e falhar quando consumido, mesmo se for
  um SVG válido. A recarga usa a preferência salva (`main_window.cpp:1039–1073`),
  embora o menu possa ter mudado a variante em memória. Remover a variante ativa
  pode causar troca para a salva com sucesso aparente. Fecha quando a carga e o
  decoder concordarem sobre recurso obrigatório e a recarga validar a escolha ativa.
  Cobrir SVG obrigatório e variante ativa ausente da nova versão do pacote.
- **[B] 4a-B5:** a rejeição de bytes acima do teto precede a atualização da sequência
  (`MediaProvider::Request`, `media_provider.cpp:419–427`). Um pedido antigo pendente
  ainda pode publicar depois do novo pedido recusado para o mesmo slot. DPR, cache hit
  e cadeia vazia já passam pela correção. Fecha quando um pedido mais recente para
  receptor/slot válido invalidar o anterior também nessa saída. Cobrir a recusa com
  uma resposta anterior pendente.
- **[B] 4a-B7:** `GameList::ScheduleLegacyIcons` (`game_list.cpp:723–779`) enfileira
  todos os jogos. Com cache frio e 67 pedidos, dois ficam ativos e a fila de 64 descarta
  o primeiro pendente (`media_provider.cpp:473–477`). Rolagem e pintura não voltam a
  pedir o ícone descartado, que fica vazio até outro evento global da biblioteca.
  O clone preserva o tipo e o decode síncrono saiu. Fecha quando os itens visíveis
  receberem seus ícones após saturação. Cobrir coleção maior que a fila, rolagem e
  vista textual sem pedidos.
- **Fora do diff:** nada.

**Rodou:** leitura da faixa `55a2ec7^..678b75f`, duas sondas C++20 no leitor real e
`git diff --check`. B2, B6, D1 e D2 conferidos por leitura e pelos casos registrados em 4a.7.
**Não rodou:** validações já registradas, build MSVC e teste visual no Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 3d.3 Desenho fechado: teclado na tela e retorno ao frontend (planejador, 2026-11-25)

Substitui `3d.1` (arquivado). Todos os `[B]` conferidos no código e aceitos; `3d-D1` aceita (`qt_config.cpp:252`). Classe: **contrato**.

1. **Consumo antes do jogo (`3d-B1`; `hotkeys.cpp:189`, `npad.cpp:443`):**
   - Interceptador síncrono na leitura de botões em `EmulatedController` / antes de `npad.cpp:443`, separado por dispositivo (`Player1` e `Handheld`): ao fechar a sequência configurada de `"Return to Frontend"`, suprime os bits da sequência para o jogo, trava a entrega ao jogo naquele dispositivo e enfileira a abertura do menu com a geração da sessão.
   - Combinação parcial solta antes de fechar entrega normal ao jogo; desconexão do dispositivo limpa o estado retido. Na retomada ao jogo, a entrega ao jogo só reabre após soltura de todos os botões retidos naquele dispositivo; `ControllerRouter::StopRepeat()` limpa qualquer repetição.
2. **Máquina de estados única (`3d-B2`; `main_window.cpp:2126, 2260, 3159`, `theme_host.cpp:133`):**
   - `FrontendReturnState` (`Idle`, `InGame`, `InFrontendMenu`) em `MainWindow`, guardando `paused_by_return`, `was_fullscreen`, `single_window` e `session_gen`.
   - `EnterFrontendMenu` (só em `InGame` com `session_gen` atual): preserva pausa prévia do usuário (só pausa se rodando), sai de fullscreen temporariamente se `was_fullscreen`, abre menu com ações explícitas (**Continuar**, **Configurações**, **Parar jogo**); em janela única não exibe `LibrarySurface` oculta — foca o menu/janela; em janela separada foca a janela principal.
   - `LeaveFrontendMenu(resume)`: `Continuar`, `B` ou `OnPauseContinueGame` (`:3159`) passam pela mesma transição — fecham o menu, restauram fullscreen se `was_fullscreen`, focam `render_window`, armam a guarda de soltura de `3d-B1` e só retomam se `paused_by_return`. Parada cancelada mantém estado; limpeza definitiva e incremento de `session_gen` ocorrem no término real (`:2260`), descartando eventos enfileirados de sessão anterior.
3. **Teclado na tela e modal exclusivo (`3d-B3`; `controller_router.cpp:151`, `game_list.cpp:210`):**
   - `SearchKeyboard` (`src/yuzu/theme/search_keyboard.{h,cpp}`): `QDialog` modal leve com `A`–`Z`, `0`–`9`, `Espaço`, `Apagar`, `Limpar`, `Concluir` (`tr()` + `RetranslateUI`, sem tamanho fixo apertado para 150%).
   - Com `QApplication::activeModalWidget() != nullptr`, `ControllerRouter::Press` encaminha **apenas** setas, `A` e `B` ao modal e ignora `X`, `Y`, `L`, `R`, `Minus`, `Plus` (`X` repetido não reabre modal nem dispara ação global).
   - `open_search` (`X`): se `SearchPart()` estiver oculto ou ausente do tema, mostra o campo transitório (`SetFilterVisible(true)`) antes de abrir `SearchKeyboard`. `SearchKeyboard` guarda `QPointer<QWidget> return_focus` e, tanto em `B` quanto em `Concluir`, devolve foco ao acionador vivo ou a `game_list->CurrentView()`. Teclado físico em `GameListSearchField` não abre o modal nem dispara boot acidental.
4. **Persistência de atalho (`3d-D1`; `qt_config.cpp:252`):** registrar `"Return to Frontend"` em `UISettings::default_hotkeys` (vazio por padrão) com ida e volta por Configurar atalhos (vazio e conflito).
5. **Testes (`qt-library-harness` + teste do filtro de entrada):**
   - Filtro de entrada: máscara entregue ao jogo na abertura e saída em `Player1` e `Handheld`, combinação parcial, desconexão e geração de sessão descartando evento velho.
   - Modal: `X` abre (inclusive com busca oculta), `X` repetido/Y ignorados, setas + `A` filtram `GameList`, `B` e `Concluir` devolvem foco ao acionador vivo ou coleção, 100% e 150%, teclado físico sem boot acidental. Mutações caem. Windows confirma `ControllerShortcut` real em fullscreen e janela separada.

### 4a.9 Fechamento do parecer 4a.8 (planejador, 2026-11-27)

Todos os 5 `[B]` restantes foram conferidos no código e aceitos (decisão do usuário por delta cirúrgico; `4a.6` e `4a.7` arquivadas no registro). Delta dirigido ao codador:

1. **`4a-B1` (`theme_host.cpp:108-122`):** nas ações de variante em `ThemeHost::ShowFilterMenu`, checar `ApplyProblem` retornado por `Apply`, registrar `LOG_ERROR` e informar o erro ao usuário (sinal ou aviso) mantendo a composição ativa intacta.
2. **`4a-B3` (`manifest.cpp:1082`):** em `ResolveLayout`, passar um coletor `std::vector<Warning>` para `BuildLayoutSet` ao popular `resolved_cache`, expondo os avisos de clamp composto (caminho, valor lido e usado) uma única vez por combinação (sem duplicar em resize) e logando-os na aplicação.
3. **`4a-B4` (`package.cpp:229-234`, `main_window.cpp:1043-1073`):** (a) alinhar `ValidatePackageSources` com `DecodeFileBounded` para que `package:` em `image.sources` recuse `.svg` na carga (mantendo `.svg` apenas para ícones); (b) em `MainWindow::ApplyTheme`, quando for recarga (`!allow_layer_recovery`), validar contra a escolha ativa em memória (`theme_host->Current()`) em vez de reler `appearance_choice`, recusando se a variante ativa sumiu do pacote. Cobrir SVG obrigatório e variante ativa ausente no reload.
4. **`4a-B5` (`media_provider.cpp:419-427`):** mover o avanço de `next_seq`/`latest_seq_by_slot` para antes da recusa de `encoded_icon_bytes.size() > MaxInputBytes`, invalidando pendentes antigos do mesmo `(receiver, slot_id)`. Cobrir com teste de recusa após pedido pendente.
5. **`4a-B7` (`game_list.cpp:723-780`):** não enfileirar toda a coleção de uma vez em `ScheduleLegacyIcons`; solicitar ícones sob demanda para os itens visíveis no viewport atual e re-solicitar ao rolar (para itens ainda sem `DecorationRole`), garantindo entrega após saturação da fila de 64 e mantendo zero pedidos quando `game_icon_size == 0` / vista textual. Cobrir coleção > 64 itens, rolagem e vista textual sem pedidos.

### 4a.10 Relato: cinco bloqueios do delta 4a (codador, 2026-11-28; `f84c11e..1543ce4`)

| Campo | Resultado |
| --- | --- |
| Item | `4a-B1`, `4a-B3`, `4a-B4`, `4a-B5` e `4a-B7`, cinco commits na `ui/temas-v1`. |
| Harnesses | `theme-manifest-harness`: 171 asserções, 22 casos de esquema e `path_lint` em 31 arquivos. `qt-library-harness`: 9 casos por escala, 1.124 asserções a 100% e 1.138 a 150%. `qt_lint.py` passou. |
| Mutações | 6 de 6 falharam por asserção. O controle passou. As mutações de B4 cobriram separadamente a aceitação de SVG em uma fonte obrigatória e a leitura da preferência salva na recarga. |
| MSVC | `sh tools/msvc-check/run.sh c87b428`: 10 arquivos conferidos, 0 achados. |
| Não compilou na nuvem | Nenhum dos arquivos do delta ficou sem conferência sintática. |
| Só o Windows confirma | Build MSVC e comportamento visual dos temas em execução. |
| Custo esperado | O delta se limita ao frontend e à carga de temas e ícones. |
| Lacunas locais decididas | A biblioteca limita os pedidos próprios de ícones a dois em paralelo e usa a conclusão para voltar a verificar o viewport atual. |
| Parei por | Fim da entrega. |

**Leitura do planejador (2026-11-28).** Veredito: segue ao revisor (`4a.11`). Conferi: 5 commits cirúrgicos por item (`4c0f7ea..1543ce4`), diff em `src/` alinhado a `4a.9`, `theme-manifest-harness` rodado aqui (171 asserções + `path_lint` 31), `qt_lint.py` (267/28), `docs_check` (6 commits) e `code_index` com 0 problemas; 6/6 mutações e `msvc-check` (10/10, 0 achados) registrados no relato. Discordo de: nada que bloqueie.

### 4a.11 Parecer do delta sobre `1543ce4` (revisor, 2026-11-28)

**Veredito:** aprovado. [B] abertos: nenhum. Fechados nesta rodada `4a-B1`, `4a-B3`,
`4a-B4`, `4a-B5` e `4a-B7`.

- `4a-B1`: o caso de `tilt` ativo e variante `tree` verifica o erro pelo menu
  e a preservação da composição. O sinal de `ThemeHost::SelectLibraryVariant`
  chega ao aviso de `MainWindow::InitializeTheme`.
- `4a-B3`: a fixture confere mínimo lido 200, aplicado 150 e caminho JSON.
  A consulta de resize preserva o aviso para `ThemeHost::Apply`, que o registra
  uma vez por combinação resolvida.
- `4a-B4`: `ValidatePackageSources` recusa SVG obrigatório na carga e
  `ValidateStyleResources` mantém suporte a SVG para ícones.
  `OnReloadTheme` valida a escolha ativa pela recarga transacional. O caso
  com a variante removida verifica a preservação da escolha, da raiz e do catálogo.
- `4a-B5`: a recusa por excesso de bytes já invalida a resposta pendente para o
  mesmo receptor e slot. O caso registrado verifica que a resposta antiga não publica.
- `4a-B7`: o caso com 75 itens verifica a entrega após rolagem sem descarte na fila
  e zero decodificações adicionais em modo textual e com tamanho zero. A leitura de
  `GameList::RequestVisibleLegacyIcons` confirma o limite de dois pedidos e o
  reagendamento ao rolar e ao liberar um slot.
- **[D] 4a-D3:** em grade e carrossel, `GameList::RequestVisibleLegacyIcons`
  pode chamar `visualRect` em toda a projeção a cada passagem, inclusive depois
  de decodificar um ícone. O custo em coleções grandes segue sem medida.
  Se a rolagem mostrar atraso, medir e considerar enumerar só a faixa visível.
- **Fora do diff:** nada.

**Rodou:** leitura de `4c0f7ea^..1543ce4` e dos casos e resultados de 4a.10,
e `git diff --check`. **Não rodou:** validações já registradas em 4a.10.
Build MSVC e teste visual seguem pendentes no Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4b.1 Rascunho de desenho: widgets visuais, Estúdio, Sala e Vitrine (planejador, 2026-11-28)

Classe: **contrato** (mexe no construtor de árvores `BuildHost`, na projeção/delegate de `GameList`, no carrossel projetivo e no catálogo de pacotes embutidos). Constrói sobre a base de `4a` (`manifest.h`, `media_provider.{h,cpp}`, `theme_host.{h,cpp}`).

1. **Folhas de composição, tamanho fino, destaque e busca (`host.{h,cpp}`, `theme_host.{h,cpp}`, `search_field.{h,cpp}`):**
   - `BuiltLayer` deixa de descartar `Details`, `Text`, `Image` e `Hints` (`host.cpp:61-66`) e passa a expor os widgets ligados à seleção ativa (com atualização por sinal de seleção da `GameList`, sem reindexar a coleção) e a barra `Hints`.
   - `minSize` / `maxSize` (`Node::min_size`/`max_size`, px lógicos; `0` = sem limite): aplicados via `setMinimumSize`/`setMaximumSize` em qualquer nó. Se a soma dos mínimos comprimir algum nó na janela, registrar `LOG_WARNING` único por combinação/tamanho com caminho JSON.
   - `actions` com `emphasis == Emphasis::Primary`: marca o botão com propriedade Qt (`themeEmphasis="primary"`) estilizada no QSS com `accent` (ou `accentGradient` quando definido) e texto de contraste AA.
   - `search`: exibe o atalho ativo do comando de busca (quando configurado) como dica visível no `GameListSearchField`.
   - `details`: container que acompanha a seleção ativa (recolhe ou mostra estado neutro quando a coleção está vazia). `text`: lê `title`, `description` (`DescriptionRole`), `programId`, `fileType`, `size`, `playTime` ou `ordinal`; **quando o valor estiver vazio (como `description` ausente), oculta o widget (`setVisible(false)`)** para recolher o espaçamento. `image`: pede ao `MediaProvider` com `sources`, `fit`, `align`, `effects`, tamanho lógico do widget e `devicePixelRatioF()`, re-pedindo em resize; com `accentFrom: "cover"`, aplica a cor retornada no escopo local (ou cai em `style.accent`). `hints`: barra horizontal traduzível (`tr()`) montada a partir da tabela de ações do controle (`ControllerRouter` / `pad.h`), sem texto codificado por tema.
2. **Vista `list` plana e delegate parametrizado (`host.cpp:50-52`, `game_list.{h,cpp}`, `game_card.{h,cpp}`, `game_tree.{h,cpp}`):**
   - `View::List` passa a usar `QListView` em `ListMode` sobre a mesma `GameListProjection` (preservando seleção, foco, filtro e ordenação). Quando `rowFields` omite `icon` (ou em `list` puramente textual), faz **zero** pedidos ao `MediaProvider`.
   - `rowFields` (em `tree`, `list`, `grid` e `carousel`) e `cardRows` (em `tree`/`list`): o delegate lê os papéis existentes (`DisplayRole`, `ProgramIdRole`, `FileTypeRole`, `SizeRole`, `PlayTimeRole`, `IconSourceRole` e `row + 1` para `ordinal`), distribui nas linhas 1 e 2 com `align` (`start`/`end`). Quando `rowFields` está vazio em `tree`/`grid`/`carousel`, mantém o desenho atual do Clássico sem regressão.
   - Sem efeitos por quadro na pintura: `accentGradient` e `focusGlow` (`> 0`) pré-renderizados em cache por `(tamanho físico, cores, raio, DPR)`; moldura `frame` (9 fatias) fatiada uma vez por `(imagem, tamanho, DPR)`; `accentFrom: "cover"` lido do resultado já decodificado pelo `MediaProvider`.
3. **Carrossel em profundidade e perspectiva (`carousel.{h,cpp}`, `game_card.{h,cpp}`):**
   - Ativado em `GameCarousel` quando o nó `collection` (`view: carousel`) configura `focusAnchor != 0.5`, `neighborScale < 1.0`, `overlap > 0`, `visibleNeighbors` diferente do plano, `tilt != 0` ou `tiltStep != 0`; nos demais casos mantém a faixa plana atual.
   - Geometria e ordem de pintura: item selecionado centrado em `focusAnchor` da largura útil; vizinhos até `visibleNeighbors` de cada lado escalados por `pow(neighborScale, dist)` e aproximados por `overlap`; pintura das bordas para o centro (**focado desenhado por último**).
   - Perspectiva (`tilt`, `tiltStep`): `QTransform` projetivo (`rotate(angle, Qt::YAxis)`) sobre o cartão pré-renderizado; com seleção parada, cache do cartão transformado por `(index, dist, size, dpr)`.
   - Coerência de interação (`6` e `4.0d`): `indexAt(point)` testa os itens visíveis na **ordem inversa da pintura** (focado primeiro) usando a inversa do `QTransform` projetivo; `visualRect(index)` devolve o retângulo envolvente transformado. Com movimento reduzido (`ReduceMotion`), a seleção e a rolagem saltam imediatamente preservando a hierarquia de tamanhos.
4. **Pacotes oficiais Estúdio e Sala + `options` no menu (`src/yuzu/theme/packages/{studio,living-room}/theme.json`, `themes.qrc`, `catalog.cpp`, `theme_host.{h,cpp}`):**
   - Embutir `studio` (**Estúdio**: barra superior com busca e filtros, grade de capas + painel lateral `details` com `image`/`text`/`actions` `emphasis: primary`, variante `titles` em `list` sem `icon`, breakpoint estreito que oculta/empilha `details`, `options` de esquema de cor) e `living-room` (**Sala**: arte de fundo com `fade`/`dim`, `title`, `description` recolhível e `play` primário sobre `collection` `carousel` em profundidade, mais `hints` no rodapé e `options` de esquema/arte).
   - Ambos entram em `themes.qrc` e são carregados pelo mesmo `ParseManifest`/`LoadPackage` do catálogo (zero `if` por nome ou ID de tema no C++).
   - `ThemeHost::ShowFilterMenu` passa a expor os `OptionGroup` da camada ativa como submenus marcáveis (preservando ordem declarada), aplicando por `Apply` com o mesmo diagnóstico `VariantApplyFailed` de `4a-B1`.
5. **Testes (`theme-manifest-harness` e `qt-library-harness`):**
   - `theme-manifest-harness`: validar `classic`, `studio`, `living-room` e fixture `vitrine` (0 erros; combinações de variantes, `options` e breakpoints resolvem sem conflito).
   - `qt-library-harness` (100% e 150%): (a) `details`/`text`/`image`/`hints` acompanham a seleção, `description` ausente recolhe (`!isVisible()`), `minSize`/`maxSize`, `emphasis: primary` e atalho visível em `search`; (b) `studio` variante `titles` (`list` sem `icon`) faz zero pedidos ao `MediaProvider`; (c) `living-room` carrossel em profundidade + `tilt`: ordem de pintura (focado por último), clique em área sobreposta/inclinada via `indexAt` bate com `visualRect`, movimento reduzido salta imediato mantendo hierarquia; (d) combinações cruzadas (`classic` UI + `living-room` library e `studio` UI + `classic` library) preservam seleção e foco sem reindexar; (e) troca de `options` no menu aplica e rejeita conflito com diagnóstico. Mutações caem.

### 4b.2 Parecer do desenho sobre `c10e8162a` (revisor, 2026-11-28)

**Veredito:** bloqueado. [B] abertos: `4b-B1` a `4b-B8`.

- **[B] 4b-B1 — gramática dos detalhes.** `LayoutReader::Read` (manifest.cpp)
  rejeita `children` em `details` e admite só `title`, `description` e `playTime`
  em `text.field`. O Estúdio de 4b.1 usa detalhes com filhos e promete quatro campos
  adicionais. Fecha com o contrato de filhos e campos explicitado no leitor e no
  esquema, preservando o `details` sem filhos da v1, e com fixtures para a forma
  usada pelo pacote e para um campo inválido.
- **[B] 4b-B2 — publicação de mídia da seleção.** `GameList::RestoreCursor` bloqueia
  sinais da seleção. Ligar as folhas só a `currentChanged` deixa o primeiro
  conteúdo ou a seleção restaurada sem atualização. O provedor de `GameList` recebe
  raiz vazia e serve ícones legados. `MediaProvider::Request` só invalida a sequência
  por novo pedido ou cancelamento e pode descartar um pendente sem callback.
  Fecha com fonte do snapshot canônico após encaixe/restauração, dono e raiz dos
  pedidos, invalidação e limpeza quando a seleção some ou a composição troca, e
  entrega para os slots ainda visíveis sob rajada de seleção/resize. Testar A → B
  sem arte → vazio, com resposta atrasada de A, troca de tema e retorno a uma entrada.
  Renderizar também a Vitrine offline com só título e ícone. O teste de manifesto
  sozinho não cobre logo ausente, recolhimento da sinopse nem navegação da faixa.
- **[B] 4b-B3 — dados e arte das vistas.** `SizeRole` e `PlayTimeRole` são o
  mesmo papel em colunas distintas. O índice de nome não fornece os dois, e
  na árvore `row + 1` reinicia a cada pai e inclui posições ocultas. O fluxo de
  `RequestVisibleLegacyIcons` solicita só `icon` no tamanho global e `GameCard`
  pinta `DecorationRole`. Isso não entrega capas, nem `rowFields.icon.size` por
  campo. Fecha com origem de cada campo e ordem visível definidas, política de
  capa/ícone, proporção e tamanho por vista, e atualização da demanda no viewport.
  Cobrir árvore filtrada com dois ramos, capa e fallback por ícone em Estúdio/Sala
  e distinguir zero pedidos da lista textual de eventuais imagens do painel.
  Se `titles` promete zero para a composição, o painel também tem de respeitar isso.
- **[B] 4b-B4 — geometria do carrossel.** `GameCarousel` herda navegação e
  `scrollTo` da grade uniforme. `GameList::RestoreCursor` usa scrollbar e
  `visualRect`, e `OpenCurrentContextMenu` aciona um hit-test no centro do
  retângulo. Só sobrescrever `indexAt` e `visualRect` deixa esses caminhos com
  referências diferentes. O leitor limita `tilt` e `tiltStep` isoladamente.
  A regra do ângulo acumulado precisa cobrir a transformação degenerada (por
  exemplo, 0° + 2 × 45°). Fecha com geometria comum a pintura, hit-test,
  navegação, restauração e acessibilidade, incluindo empate, extremos e
  projeção inversível. Testar teclado/controle, menu sobre a entrada alvo,
  alternância plano/profundidade e clique dentro do retângulo envolvente mas
  fora do cartão projetado.
- **[B] 4b-B5 — layout estreito.** `ApplyPatches` proíbe mudar `type` e
  `children`, e `LayoutReader::Read` não oferece visibilidade para
  `details`. Limites duros via `setMinimumSize` também podem impedir que a
  janela alcance o breakpoint que deveria resolver o excesso de largura.
  Fecha com comportamento compacto expressável no formato, acesso sob
  demanda aos detalhes e mínimos que permitam alcançar o breakpoint. Testar
  a janela dos dois lados do limite a 150%, com foco nos detalhes antes da
  travessia, e verificar a política de compressão e o diagnóstico.
- **[B] 4b-B6 — catálogo dos embutidos.** A seção 7 e `BuiltinIds` reservam
  `lounge`, enquanto 4b.1 indica `living-room`. `BuildCatalog` só recebe
  os bytes de Clássico e `ResourceIndex` só indexa externos.
  `LoadPackage` abre diretórios de disco e rejeita os IDs reservados.
  Fecha com um ID público inequívoco para Sala e um caminho de carga que
  conserve a política 4.0e e valide os recursos do Qt Resource System.
  Verificar os dois pacotes oficiais em execução, uma colisão de ID
  externo e um recurso obrigatório ausente ou inválido.
- **[B] 4b-B7 — dicas e entrada.** `pad.h` enumera botões lógicos.
  `ControllerRouter::Press` decide por foco, modal e popup se a ação existe
  naquele contexto. Uma barra montada só com os botões pode anunciar ações
  indisponíveis ou indicar o botão físico errado. Fecha com uma fonte
  compartilhada de ações válidas e do mapeamento ativo. Testar mudança de
  região e de mapeamento, e preservar a entrada no controle focado quando
  a arte decorativa estiver sobre a coleção.
- **[B] 4b-B8 — teste de recusa no menu de opções.** `ReadLayer` rejeita
  conflitos entre grupos antes de publicar o catálogo, inclusive para
  escolhas não padrão. O caso (e) de 4b.1 não pode provocar esse conflito
  em um menu de pacote carregado. Fecha separando a rejeição na carga,
  com os dois caminhos JSON, da falha de composição no menu. Usar no
  menu uma escolha válida no layout base e incompatível com a variante
  ativa, e verificar diagnóstico, item marcado e composição preservados.
- **[D] 4b-D1 — custo de cache e pintura.** A chave proposta para o cartão
  transformado inclui o índice, mas o rascunho não dá limite de memória
  nem invalidação quando chega arte ou muda a paleta. Considerar cache
  limitado à faixa ativa ou ao orçamento de bytes e conferir memória e
  repinturas em rolagem longa a 150%.
- **[D] 4b-D2 — contraste do botão primário.** O contraste sobre
  `accentGradient` depende do fundo sob o texto. Exercitar também um
  gradiente com extremos claro e escuro e considerar uma superfície
  contínua para o texto quando uma única cor não atingir AA na área.
- **Fora do diff:** nada.

**Rodou:** leitura de 4b.1, do plano e da base em `c10e8162a`, e `git diff --check`.
**Não rodou:** harnesses e Windows. A peça é um rascunho de desenho.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4a.12 Encerramento de 4a (planejador, 2026-11-28)

Entrega **4a aprovada e encerrada na nuvem** (`8654174..1543ce4`, parecer `4a.11` em `8c7d168`; `4a.8`–`4a.11` arquivadas no registro). Deixa `4a-D3` (`visualRect` em grade/carrossel em coleções grandes) registrada sem bloqueio; só medir se a rolagem mostrar atraso. Faltam build MSVC e validação visual no Windows (`windows-pending.md`).


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4b.4 Relato: widgets visuais, Estúdio, Sala e Vitrine (codador, 2026-11-29; `2694098..748e4b3`)

```text
Item: 4b. Commits: `2694098..748e4b3` (8 commits). Relato: `desenho-tecnico-ui-temas.md` 8, 4b.4.
Harnesses: theme-manifest-harness: 258 asserções (base 171), schema_check 31 casos (base 22), path_lint 34 arquivos; qt-library-harness: 9 casos / 2201 asserções a 100% e 9 casos / 2215 a 150% (base 1124 e 1138), qt_lint 273 RTTI / 31 C5245; build único -O0 do run.sh.
Mutações: 47 de 53 derrubadas por asserção (o SIGSEGV que segue um CHECK falho é da saída do processo; conta a asserção impressa antes); 6 sobreviventes, abaixo; controle 0 (a ponta passa).
msvc-check: 35 file(s): 8 checked, 0 partial, 27 not checked, 0 failed; 0 finding(s) (base `96b2334`; os 27 são Qt, sem headers no checker).
Não compilou na nuvem: `main_window.cpp` (falta `frozen/map.h`; mudança: catálogo dos três embutidos, raiz de mídia, atalho da busca, roteador nas dicas) e o alvo `yuzu` com `themes.qrc`.
Só o Windows confirma: build MSVC; leitura de `:/themes/<id>/...` via `QStringFromPath` no Windows; aparência de Estúdio, Sala e Vitrine com jogos reais a 100% e 150%; custo de pintura do carrossel em rolagem longa (4b-D1).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; só a biblioteca Qt (pintura e pedidos de mídia).
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Lacuna decidida, capa nos cartões:** grade e carrossel pedem `cover` → `icon` quando o nó declara `rowFields`; sem `rowFields` ficam os cartões e ícones do Clássico (critério por dado, sem `if` por tema). Estúdio e Sala declaram `rowFields`.
- **Lacuna decidida, "mapeamento ativo" (`4b-B7`):** não havia rótulo por estilo de controle no frontend; `ControllerRouter::SetButtonLabels` guarda o rótulo de cada `PadButton` (padrão: controle completo) e emite `MappingChanged`. Ninguém no `MainWindow` troca os rótulos ainda.
- **Lacuna decidida, movimento reduzido:** não existe preferência; `GameList::SetReduceMotion` liga o salto (o `MainWindow` não chama, então vale a animação normal, como "Auto sem indicação" de 10).
- **Lacuna decidida, detalhes sob demanda:** o menu principal (+) ganha "Details" quando o layout resolvido oculta um `details`; abre um popup com o mesmo nó reconstruído.
- **Lacuna decidida, aviso de compressão:** uma linha por (chave resolvida, caminho JSON, `minSize` declarado), não por tamanho da janela.
- **Lacuna decidida, menu de `options`:** só os grupos da camada de biblioteca (o menu − já é o da biblioteca).
- **Desvio corrigido fora do desenho:** `stack` desenhava o primeiro filho por cima (`StackAll` eleva o atual); agora a ordem de declaração é a de pintura. E `GameList::CancelLegacyIcons` cancelava todos os slots do provedor; agora só os dela, senão o pedido de uma folha feito antes da troca de demanda morria sem callback.
- **Esquema:** `children` de `details` restringe só o tipo dos filhos diretos; a proibição em todo o subárvore fica no leitor.
- **`accentFrom: cover`:** o escopo é o `details` da imagem, senão o pai da imagem; na Sala o fundo pinta a cena e o logo pinta o painel.
- **Mutações sobreviventes:** foco em `details` dobrado (`n-focus`, `n-hide`, `n-both`): o `QPointer` do botão morto já leva o foco à coleção; a regra explícita fica para não depender da ordem dos eventos (hipótese). Menu de contexto pelo centro do retângulo (`c-menu`): no cartão focado os dois pontos caem no mesmo cartão. `f-raise` e `f-current` sozinhos: cada um ordena uma pilha de dois filhos; os dois juntos caem.
- **Não rodou:** compilação do `main_window.cpp` e do alvo `yuzu`; nada no Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4b.5 Leitura do planejador (planejador, 2026-11-29)

Veredito: **segue para a revisão do diff** (`04e866e..748e4b3`). Conferido: os 8 commits no remoto; `theme-manifest-harness` (258 asserções, `schema_check` 31, `path_lint` 34) e `qt-library-harness` (9 casos / 2201 a 100% e 2215 a 150%) rodados de novo por mim, iguais ao relato; `docs_check --check`, `--commits 96b2334..HEAD` e `code_index --check` sem problema. Não conferi o código linha a linha (é do revisor).

- **Lacunas decididas pelo codador:** aceitas como estão, salvo parecer contrário. `SetReduceMotion` e `SetButtonLabels` ficam sem chamador até a entrega 5 (Aparência traz movimento reduzido Auto/Ligado/Desligado, seção 10; rótulo por estilo de controle entra com ela), e "Auto sem indicação" já é animação normal.
- **Para o revisor olhar com cuidado:** capa nos cartões ligada por `rowFields` declarado (critério por dado); menu de `options` só na camada de biblioteca (o desenho diz "camada ativa"); as duas correções fora do desenho (`stack` e `CancelLegacyIcons`); as 6 mutações sobreviventes.
- **Só o Windows:** `main_window.cpp` e o alvo `yuzu` não compilaram na nuvem (falta `frozen`), e os 27 arquivos Qt saem "not checked" no `msvc-check`.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4b.7 Fechamento do parecer 4b.6 (planejador, 2026-11-29)

`4b-B9` e `4b-B10` aceitos (verificado: `carousel.cpp:376-430`, `host.cpp:89,189`). Entram no delta, um commit e um caso cada: `4b-D8` (`AGENTS.md` 5.2), `D6`, `D7`, `D3` (amostrar o gradiente na resolução do estilo), `D5` e `D9`; motivo: dado ou imagem errados na tela, locais e baratos. `D4`: mutante equivalente, aceito.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4b.6 Parecer do diff sobre `748e4b3` (revisor, 2026-11-29)

**Veredito:** bloqueado. [B] abertos: `4b-B9`, `4b-B10`. Relato `4b.4` e leitura `4b.5` no registro.

- **[B] 4b-B9:** o cache de cartões do carrossel em profundidade é chaveado pela linha e não cai quando a linha muda de jogo (filtro, ordenação, repovoamento): a faixa pinta o cartão de outro jogo (4b.3 item 4). Evidência: `carousel.cpp:401-430` (`CardPixmap` reaproveita por `row`, `selected` e tamanho); `GameListProjection::Rebuild` faz `beginResetModel` (`game_list_projection.cpp:154`) e `GameCarousel` não trata reset, inserção, remoção nem `layoutChanged`. Sonda em `ExerciseDepthCarousel` (verificado): linha 0 selecionada com "Strip 6", filtro "Strip 4"; o `grab()` do viewport difere do feito com o cache limpo. Fecha quando: o cache cai (ou é chaveado pela entrada) nesses sinais, e um caso em profundidade filtra ou reordena e compara com o quadro de cache limpo; a mutação que tira a invalidação cai.
- **[B] 4b-B10:** `visible: false` não vale no primeiro nem no último filho de `stack`: `Build` esconde antes de inserir (`host.cpp:89`), `QStackedLayout::insertWidget` faz `setCurrentIndex` (e `show()`) no primeiro, e `BuildStack` faz `setCurrentIndex(count - 1)` (`host.cpp:189`). Na Sala, `art: plain` deixa o `backdrop` visível e pedindo arte. Evidência (verificado): Qt 6.4.2 isolado mostra os dois; sonda depois de `plain` e do laço de eventos: `backdrop->isVisible() == 1`, `Requests() == 1`. O `CHECK` de `theme.cpp:3469` é vazio: roda antes do `show` enfileirado da composição nova e falha depois do laço. Por isso `f-raise` e `f-current` sobrevivem (pilha de dois filhos visíveis). Fecha quando: a visibilidade declarada vale depois da inserção em qualquer layout, sem `setCurrentIndex` que mostre filho; a Sala confere `isVisible()` falso e zero pedidos do `backdrop` depois do laço; um `stack` de três filhos com o primeiro ou o último escondido confere visibilidade e ordem; `f-raise` e `f-current` caem sozinhos.
- **[D] 4b-D3:** o AA do primário só confere as pontas (`style.cpp:99`, fiel a 4b.3), mas o Qt interpola em sRGB e o pior ponto pode ser o meio: `#f20253` → `#0e8b34` com texto preto dá 4,91 e 4,76 nas pontas e 2,88 no meio (calculado; hipótese na tela). O texto de cartão e linha selecionados olha só `gradient[0]` (`game_card.cpp:129`). Alternativa: amostrar o gradiente.
- **[D] 4b-D4:** `n-focus`, `n-hide` e `n-both` são equivalentes enquanto a raiz antiga é escondida e a restauração exige `isVisible()` (`theme_host.cpp:668`): aceitas; uma das regras é redundante.
- **[D] 4b-D5:** `c-menu` é equivalente com o cartão assentado (simulação da geometria do fixture, hipótese). No salto longo animado o atual sai da faixa, `ProjectedCenter` devolve `QPoint()` (`carousel.cpp:258`) e o menu testa `(0, 0)`. Alternativa: `SettleOn(current)` antes do menu.
- **[D] 4b-D6:** expandir, recolher e reordenar só marcam `tree_ordinals_stale` (`game_list.cpp:187`): o `ordinal` da folha fica velho até a próxima seleção. Alternativa: `PublishSelection()` nesses sinais.
- **[D] 4b-D7:** o popup de detalhes monta as folhas sem `resources` nem `accentFrom` (`theme_host.cpp:241`): `package:` num `image` de `details` não carrega nele.
- **[D] 4b-D8:** depois de `ReloadTransactional`, folhas antigas guardam `LeafContext::resources` solto até o `deleteLater`; só não o leem porque a raiz antiga está escondida e `ImageLeaf::Request` sai em `!isVisible()` (verificado por leitura). Alternativa: copiar o mapa no contexto.
- **[D] 4b-D9:** rótulos dos botões traduzidos só no construtor (`controller_router.cpp:35`); `LanguageChange` reusa o antigo.
- **Lacunas e correções fora do desenho:** capa por `rowFields`, `options` só da biblioteca, movimento reduzido e rótulos sem chamador, detalhes pelo menu (+) e aviso por `minSize` declarado: aceitas, por dado e sem `if` por ID. `CancelLegacyIcons` por slot está certa (verificado). A correção do `stack` acerta a ordem e abre `4b-B10`.
- **Fora do diff:** nada. O agente auxiliar só tem `tools/qt-check/` não rastreado, sem mudança de tema.

**Rodou:** `qt-library-harness` três vezes com sondas desfeitas (9 casos / 2201 a 100% e 9 / 2215 a 150% nas duas primeiras; a terceira falha no `CHECK` da Sala); Qt 6.4.2 isolado para `QStackedLayout`; contas do AA e da geometria em Python. **Não rodou:** `theme-manifest-harness` e mutações (já rodados, sem suspeita); `msvc-check`; `main_window.cpp` e alvo `yuzu` (sem `frozen`); Windows.

### 4b.8 Relato: delta de 4b.6 (codador, 2026-11-30; `1c81a57..039eb87`)

```text
Item: 4b (B9, B10, D3, D5–D9), 8 commits.
Harnesses: qt-library 9 casos / 2292 asserções (100%), 9 / 2306 (150%); qt-check 23 ok.
Mutações: 11 de 11 derrubadas (f-raise, f-current sozinhos).
msvc-check: 0 finding(s).
Não compilou na nuvem: alvo `yuzu`.
Só o Windows confirma: Sala, carrossel.
Custo esperado: nenhum.
Lacunas locais decididas: atual da pilha = último visível; texto por `BestOnGradient`.
Parei por: fim.
```


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4b.3 Desenho fechado: widgets visuais, Estúdio, Sala e Vitrine (planejador, 2026-11-28)

Substitui `4b.1` (`4b.1` e `4b.2` arquivadas no registro). Todos os `[B]` (`4b-B1`–`4b-B8`) foram conferidos no código e aceitos; as duas `[D]` (`4b-D1`, `4b-D2`) foram aceitas (evitam leak/stale e garantem contraste AA). Classe: **contrato**.

1. **Gramática de `details`, `text.field` e `visible` (`4b-B1`, `4b-B5`; `manifest.cpp:406-468`, `theme-v1.schema.json`):**
   - `Kind::Details` passa a aceitar `children` opcional (`row`, `column`, `stack`, `text`, `image`, `actions`; nunca `collection` nem `libraryHost`), `gap` e `padding`; `details` sem filhos continua válido (compatibilidade v1: título, sinopse recolhível, tempo jogado e botão `play`).
   - `Kind::Text` amplia `field` no leitor e no esquema para o vocabulário fechado `title`, `description`, `playTime`, `programId`, `fileType`, `size`, `ordinal` (qualquer outro valor é `Error`).
   - `visible` (booleano, padrão `true`) é aceito em qualquer nó de layout e mutável por `ApplyPatches` (variantes, `options` e breakpoints), permitindo ocultar `details` em janela estreita ou na variante textual `titles` sem mudar `type`/`children`.
2. **Publicação de mídia da seleção e folhas (`4b-B2`; `game_list.cpp:566-631`, `media_provider.{h,cpp}`, `host.{h,cpp}`):**
   - `GameList` expõe `EntrySnapshot` (`valid`, `program_id`, `full_path`, `title`, `description`, `file_type`, `size_text`, `play_time_text`, `ordinal`, `icon_source`) e emite `SelectedEntryChanged(EntrySnapshot)` em toda transição real: `currentChanged`, fim de `RestoreCursor` (mesmo com `QSignalBlocker`), `SetComposition`, `SetCollectionView` e `RefreshList`/filtro.
   - `MediaProvider` recebe o diretório real `<user_dir>/media/` em `MainWindow` (injetável nos testes), adiciona `CancelSlot(QObject*, QStringView)` (avança `latest_seq_by_slot` e remove pendentes da fila daquele slot) e faz coalesce na fila por `(receiver, slot_id)` sob rajada de seleção/resize.
   - `BuiltLayer` expõe os widgets de `Details`, `Text`, `Image` e `Hints` (`host.cpp:61-66`): `Text` recolhe (`setVisible(false)`) quando o valor está vazio (ex.: `description` ausente); `Image` pede com `sources`, `fit`, `align`, `effects`, tamanho lógico e `dpr`, limpa pixmap/acento e chama `CancelSlot` quando a seleção fica vazia ou muda para entrada sem arte, e aplica `accentFrom: "cover"` no escopo local (ou `style.accent`); `search` exibe o atalho do comando de busca quando configurado.
3. **Dados, ordem visível e arte das vistas (`4b-B3`; `game_list_p.h:288,329`, `game_list.cpp`, `game_card.{h,cpp}`):**
   - `SizeRole` (`COLUMN_SIZE`) e `PlayTimeRole` (`COLUMN_PLAY_TIME`) são lidos da coluna irmã (`siblingAtColumn`), `FileTypeRole` de `COLUMN_TYPE`, e `ProgramIdRole`/`DisplayRole`/`DescriptionRole`/`IconSourceRole` da coluna 0. `ordinal` é `proxy_row + 1` na projeção plana e posição 1-based em `VisibleGames()` na árvore (pulando pastas e linhas filtradas).
   - `View::List` usa `QListView` em `ListMode` sobre `GameListProjection` (`host.cpp:50-52`). Em `grid`/`carousel`, cartões pedem `{"cover", "icon"}` no tamanho físico do cartão (`× dpr`, preservando proporção); em `tree`/`list` com `rowFields`, `icon` pede `{"icon"}` em `field.size` (16–64 px lógicos × DPR). Sem `icon` em `rowFields` e sem `image` visível em `details` (como na variante `titles` do Estúdio), a composição inteira faz **zero** pedidos ao `MediaProvider`.
   - `rowFields` vazio em `tree`/`grid`/`carousel` preserva o Clássico atual. `accentGradient`, `focusGlow` (`> 0`) e moldura `frame` (9 fatias) são pré-renderizados em cache por `(tamanho físico, cores/imagem, raio, DPR)` sem efeitos por quadro; `cardRows` pinta pasta/jogo como cartão.
4. **Geometria unificada do carrossel em profundidade e perspectiva (`4b-B4`, `4b-D1`; `carousel.{h,cpp}`, `game_list.cpp:616,690`):**
   - `GameCarousel` centraliza a geometria em um único helper `ItemGeometry(row)` usado por `paintEvent`, `indexAt`, `visualRect`, `scrollTo`, `moveCursor`, `RestoreCursor` e `OpenCurrentContextMenu` (menu abrindo sobre o ponto central projetado da entrada alvo).
   - Ativado quando `focusAnchor != 0.5`, `neighborScale < 1.0`, `overlap > 0`, `tilt != 0` ou `tiltStep != 0` (mantendo a faixa plana no padrão): item atual em `focusAnchor`, vizinhos até `visibleNeighbors` escalados por `pow(neighborScale, dist)` e aproximados por `overlap`, pintura das bordas para o centro (**focado por último**).
   - Ângulo acumulado limitado a `std::clamp(tilt + dist * tilt_step, -60.0, 60.0)` (longe da singularidade de `±90°`), com verificação `transform.isInvertible()`. `indexAt(point)` testa os visíveis na ordem inversa da pintura (desempate determinístico) usando `inverted().map(point)` contra o retângulo local (clique no `visualRect` fora do cartão projetado retorna inválido ou o vizinho atrás).
   - Movimento reduzido (`ReduceMotion`) salta seleção/rolagem imediatamente mantendo hierarquia. Cache de cartões transformados limitado à faixa ativa (`2 * visibleNeighbors + 1`, teto 8 MiB) e invalidado ao chegar arte ou mudar paleta/DPR (`4b-D1`).
5. **Layout estreito, `minSize`/`maxSize` e contraste do botão primário (`4b-B5`, `4b-D2`; `host.cpp`, `theme_host.cpp`, `style_apply.cpp`):**
   - `minSize` não impõe `minimumWidth` duro na `MainWindow` que impeça alcançar breakpoints: atua como tamanho preferencial/interno; quando a soma dos mínimos excede o espaço do container, o Qt comprime e `ThemeHost` registra `LOG_WARNING` único por `(resolution_key, size)` com caminho JSON.
   - Ao cruzar um breakpoint que oculta `details` (`visible: false`), se o foco estava dentro de `details`, move o foco para `game_list->CurrentView()`; acesso sob demanda aos detalhes permanece disponível por comando/ação registrada (menu/contexto).
   - `emphasis: primary` (`themeEmphasis="primary"`): verifica contraste WCAG AA (`≥ 4.5:1`) contra **ambas** as pontas de `accentGradient`; se uma única cor de texto não atingir AA nas duas pontas, usa superfície sólida `accent` (`4b-D2`).
6. **Catálogo de embutidos (`lounge`), `options` no menu e dicas compartilhadas (`4b-B6`, `4b-B7`, `4b-B8`; `package.h:18-22`, `catalog.{h,cpp}`, `controller_router.{h,cpp}`, `theme_host.cpp`):**
   - **ID oficial da Sala:** `lounge` (já em `BuiltinIds`, `package.h:21`; retira `living-room`). Embutir `src/yuzu/theme/packages/{studio,lounge}/theme.json` em `themes.qrc`. `BuildCatalog` recebe a lista de pacotes embutidos e valida seus recursos `:/themes/<id>/...` com o mesmo `ImageDecodeValidator` e política `4.0e`, populando `ResourceIndex` também para embutidos. Colisão de ID externo continua recusada por `IsBuiltinId`; zero `if` por nome/ID de tema no C++.
   - `ControllerRouter` expõe `ActiveHints(QWidget* focus_widget)` compartilhado com `Press` (respeitando foco, modal, popup e mapeamento ativo); `HintsBar` atualiza em `focusChanged`/mudança de mapeamento/`RetranslateUI`. `Image` decorativa em `Stack` usa `WA_TransparentForMouseEvents` e `Qt::NoFocus`.
   - `ThemeHost::ShowFilterMenu` expõe os `OptionGroup` da camada ativa como submenus marcáveis (ordem declarada), usando o mesmo diagnóstico `VariantApplyFailed` e restaurando o item marcado em caso de erro de composição.
7. **Testes (`theme-manifest-harness` e `qt-library-harness` a 100% e 150%):**
   - `theme-manifest-harness`: `classic`, `studio`, `lounge` e `vitrine` válidos (0 erros); `details` com e sem filhos; os 7 campos de `text.field` + recusa de campo inválido; `visible` em patch/breakpoint; colisão externa com `studio`/`lounge` e recurso obrigatório ausente/inválido em embutido; conflito entre grupos de `options` recusado na carga com os dois caminhos JSON (`4b-B8`).
   - `qt-library-harness`: (a) seleção A → B sem arte → vazio com resposta atrasada de A descartada, troca de tema e retorno, e **Vitrine** renderizada offline só com título + ícone (logo ausente, sinopse recolhida, faixa navegável); (b) árvore filtrada com 2 ramos conferindo `ordinal`/`size`/`playTime`, capa + fallback por ícone em Estúdio/Sala, e `studio` variante `titles` com zero pedidos na composição inteira; (c) carrossel em profundidade + `tilt` extremo (`0° + 2×45°`), teclado/controle, `OpenCurrentContextMenu` no alvo, alternância plano/profundidade, clique dentro do `visualRect` fora do polígono projetado, movimento reduzido; (d) travessia de breakpoint a 150% com foco em `details` migrando para a coleção, acesso sob demanda aos detalhes e `LOG_WARNING` de compressão único; (e) `HintsBar` acompanhando foco/mapeamento e `Image` em `Stack` sem bloquear entrada; (f) menu de `options` recusando opção válida na base mas incompatível com a variante ativa (diagnóstico, check e composição preservados); (g) contraste AA do botão primário em gradiente claro→escuro. Mutações caem.

### 4b.9 Parecer do delta `94394f8..039eb87` (revisor, 2026-11-30)

**Veredito:** aprovado. `4b-B9` e `4b-B10` fechados; D3, D5–D9 entraram; D4 aceita. Parecer `4b.6`, decisão `4b.7` e relato `4b.8` no registro. Falta o Windows (Sala, carrossel).

- **4b-B9 (verificado):** `ConnectModel` limpa o cache em `modelReset`, `layoutChanged`, `rowsMoved`, e `rowsInserted`/`rowsAboutToBeRemoved` também (`carousel.cpp:54-71,408-416`); o caso filtra e compara com o quadro de cache limpo. Mutação sem `modelReset` cai em `theme.cpp:3461` (rodada aqui).
- **4b-B10 (verificado por leitura):** `ApplyVisibility` depois da inserção (`host.cpp:94,222,329`); o atual é o último visível (`host.cpp:194-199`); todos escondidos não chamam `setCurrentIndex` e nada é mostrado. A pilha de três filhos confere visibilidade, ordem e atual; a Sala confere `isVisible()` falso e zero pedidos depois do laço. `f-raise`/`f-current` sozinhos caem pela ordem e pelo `currentIndex` (leitura do caso; não rodei).
- **D3, D5–D9:** conferidos no diff; sem defeito novo. Amostragem de 33 pontos roda só em `Apply`, não por quadro.
- **[D] 4b-D10:** cada `ImageLeaf` guarda cópia do mapa de caminhos do pacote (`leaves.h:60`, `theme_host.cpp:561`); pequeno (caminhos, só folhas de imagem), mas um `shared_ptr<const ResourceMap>` daria o mesmo tempo de vida sem cópia.
- **[D] 4b-D11:** `PublishSelection` em `layoutChanged` (`game_list.cpp:191-200`) também roda em cada ordenação; varredura insere linha a linha e fica de fora. Aceita.

**Rodou:** `qt-library-harness` uma vez com a mutação B9 (cai), desfeita. **Não rodou:** harness limpo, `qt-check` e `msvc-check` (o planejador rodou: 9/2292, 9/2306, 23 ok); demais mutações; Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 5a.1 Relato: Aparência e cores sem legado (codador, 2026-11-30; `988fcf0..HEAD`)

```text
Item: 5a. Commits: `988fcf0..HEAD` (6; um por item 1–5, mais este). Relato: este.
Harnesses: theme-manifest-harness 265 → 459 asserções, schema_check 31 → 37; qt-library-harness 9 casos, 2292 → 2396 (100%) e 2306 → 2410 (150%); qt-check `988fcf0` 23 ok e `--all` 106 ok (breakpad pulado).
Mutações: 20 de 20 derrubadas por asserção (manifesto 9, schema 2, Qt 9: ícones, `IsDark`, tokens, migração, diálogo); cada uma desfeita.
msvc-check: 20 arquivos, 6 checados, 0 achados (os Qt saem "not checked").
Não compilou na nuvem: ramos `_WIN32` de `main_window.cpp` (barra de título).
Só o Windows confirma: as sete cores ao lado da build anterior (aceite visual), barra de título clara/escura, teclado na tela e applet de controle em tema escuro, troca de ícones.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **`iconSet`, não `style.icons`:** `icons` já é o objeto de ícones por comando (`manifest.cpp`, `ReadStyle`); a enumeração fechada entrou como `iconSet` (só na camada UI), tabela `IconSets` em `manifest.h`.
- **Folha estrutural única** (`src/yuzu/theme/structure.qss`, de `default/style.qss`): as folhas antigas traziam, em todo estilo, as regras da barra de status, do applet de controle, do teclado na tela e do diálogo de overlay. Viraram uma folha só, com `palette(...)` no lugar das cores neutras e três tokens de status (claro/escuro pelo `IsDark`), sempre por baixo do QSS gerado. Saíram as imagens `qss_icons` dos indicadores do `QGroupBox` (vale o nativo). As teclas do teclado na tela mantêm as cores claras da folha padrão: primeiro candidato a papel novo se o aceite visual reprovar.
- **Cores do Clássico** (das folhas antigas; `textMuted` derivado): `default`/`default-colorful` surface `#f0f0f0`, text `#000000`, accent/focus `#314fef`, surfaceAlt `#f5f5f5`, border `#828790`, raio 4; `dark`/`dark-colorful` `#31363b`, `#eff0f1`, `#3daee9`/`#3daee9`, `#2c2f32`, `#54575b`, raio 2; `midnight-blue`/`-colorful` `#19232d`, `#f0f0f0`, `#1464a0`/`#148cd2`, `#1f2933`, `#32414b`, raio 4. `system` só nomeia `iconSet: colorful`. Nomes do pacote em português, como o nome "Clássico".
- **Link:** `AdjustLinkColor` saiu; com cores, o link é o `accent` (`MakePalette`); em `system`, o do sistema. Risco: `#1464a0` sobre `#19232d` tem contraste baixo.
- **Migração:** `UISettings::values.legacy_theme` (texto cru, sem a flag `\default`) é lido pelo `QtConfig`; `ReadThemeChoice` migra e salva a escolha; a chave sai do ini no primeiro save com escolha. `default` no Linux deixou de seguir o tema de ícones do sistema.
- **Diálogo:** `DesktopTheme::AppearancePicker` (`src/yuzu/theme/appearance_picker.*`), para o harness exercitar o diálogo; `GameListModeName` saiu de `ReadThemeChoice` e o `run.sh` o extrai junto.
- Os `.qrc` de `dist/qt_themes` só registram ícones; `style.qss` e `rc/` apagados (`.reuse/dep5` acompanha).


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 6.1 Relato: suspensão da biblioteca durante o jogo (codador, 2026-11-30; `9580eeab..HEAD`)

```text
Item: 6 (1)–(4). Commits: `9580eeab..HEAD`. Relato: este.
Harnesses: qt-library-harness 10 casos, 2561 → 2572 (100%) e 2575 → 2586 (150%).
Mutações: 6 de 7 derrubadas (lista abaixo), cada uma desfeita.
msvc-check `9580eeab`: 7 arquivos, 0 achados (todos Qt, "not checked"); qt-check 25 ok (inclui `main_window.cpp`).
Não compilou na nuvem: `MainWindow::BootGame`/`OnEmulationStopped` (o gancho; só no Windows).
Só o Windows confirma: a linha `Library during game:` e o A/B (`windows-pending.md`, linha 6).
Custo esperado: um `++` por pintura do viewport da coleção (thread da UI); nada por draw ou report.
Parei por: fim da entrega.
```

- **Gancho:** `BootGame` chama `GameList::SuspendForGame` (e `ControllerRouter::StopRepeat`) logo depois de "Vibeden starting...", antes das configurações e da carga; um `SCOPE_EXIT` chama `ResumeAfterGame` se o jogo não chegou a rodar (usuário cancelado, `LoadROM` falhou); `OnEmulationStopped` chama `ResumeAfterGame`. Os dois são idempotentes (flag `suspended_for_game`).
- **Suspenso:** rolagem e carrossel saltam (`GameCarousel::SetSuspended`, separado do movimento reduzido do jogador); `MediaProvider::Suspend`; slots de ícone liberados e sem pré-busca; `ImageLeaf` não pede e repede se a geração do provedor mudou. Retomar repede ícones e republica a seleção. Vale igual com a biblioteca oculta ou visível (janela separada).
- **Lacuna local:** com janela separada a biblioteca segue `setDisabled(true)` durante o jogo, como antes; as ações ficam onde estavam (não mudei). Pinturas contadas só no viewport da coleção, não nas folhas da composição.
- **Contadores:** `Library during game: paints=N media_requests=N media_discarded=N`, ao parar ou ao falhar o boot; pedido recusado conta nos dois.
- **Mutações:** sem a guarda do `ResumeAfterGame`; carrossel sem o salto suspenso; folha sem a geração; folha pedindo suspensa; sem contar pinturas; sem republicar a seleção. Sobreviveu: pré-busca de ícones sem a guarda (a coleção do harness não tem ícone para pedir); a guarda fica sem teste.

### 5b.1 Relato: diálogo de Aparência (codador, 2026-11-30; `9be303d0..HEAD`)

```text
Item: 5b (1)–(5). Commits: `9be303d0..HEAD`. Relato: este.
Harnesses: qt-library-harness 10 casos, 2449 → 2561 (100%) e 2463 → 2575 (150%).
Mutações: 7 de 7 derrubadas (lista abaixo), cada uma desfeita; a do `deleteLater` caiu antes num caso antigo (a checagem de órfão das nove não ficou provada sozinha).
msvc-check `9be303d0`: 10 arquivos, 0 achados (os Qt saem "not checked"); qt-check 25 ok.
Não compilou na nuvem: nada novo; `QDesktopServices` real e o `MainWindow::OnConfigure` só no Windows.
Só o Windows confirma: Abrir pasta no Explorer; cópia em `themes/` real; linha de recuperação com pacote apagado.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Parei por: fim da entrega.
```

- **Forma:** `AppearancePicker::Context` (catálogo com as raízes externas, `apply`, `preview`, `cancel`, `reload`, `themes_dir`, `recovery_note`, `open_url`) substitui os três argumentos da `5a` em `ConfigureDialog`/`ConfigureUi`; `MainWindow::OnConfigure` o monta.
- **(1)** Botão Pré-visualizar → `ThemeHost::Preview`. O destrutor do picker chama `Cancel` se a prévia segue ativa (diálogo fechado sem OK/Apply); OK com a escolha já aplicada também cancela. Aplicar que falha cancela a prévia (volta ao salvo).
- **(2)** `CreateEditableCopy` (`appearance_picker.cpp`): ID livre contra catálogo e pastas; copia para `themes/.<id>.partial-<n>`, reescreve `id`/`name` (`ordered_json`), confere com `LoadPackage` e só então renomeia; falha remove a pasta e diz o motivo na linha de estado. Embutido lido de `:/themes/<id>` (o harness agora compila `themes.qrc`). Botões por linha (interface e biblioteca); a cópia fica selecionada na linha de origem. Lacuna local: pasta `.partial` deixada por queda é listada como problema pelo catálogo (não some em silêncio).
- **(3)** Abrir pasta só com raiz externa; embutido desabilitado com dica.
- **(4)** `ThemeHost::LayerRecovery()` guarda o problema de que `ApplyWithLayerRecovery` se recuperou; `LayerRecoveryNote` usa o motivo do catálogo (`PackageProblem`) quando o pacote foi recusado, senão o do host; a nota some no primeiro `Committed`.
- **(5)** `ExerciseAppearanceDialog`: 3×3 embutidos pelo picker; cada uma aplica, mantém os combos e `Applied`, raiz anterior apagada, sem top-level sem pai; de volta a Clássico/Clássico, mesma contagem de widgets.
- **Mutações:** sem cancelar no destrutor; sem remover a pasta parcial; Abrir pasta sempre habilitado; sem gravar `LayerRecovery`; `ui_root` sem `deleteLater`; OK igual sem cancelar; nota sem o motivo do catálogo.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 5a Desenho fechado: Aparência e cores sem legado (planejador, 2026-11-30)

Decisão do usuário (2026-11-30): nada legado, tudo novo e adaptável; os estilos antigos viram variações do Clássico. Classe: **contrato**. O formato salvo da escolha que sobrevive ao `.ini` é entrega à parte (`validation-log.md`, 2026-11-30).

1. **Formato:** grupo e escolha de `options` ganham `name` opcional (texto do pacote; sem ele, o ID), que o diálogo mostra (`manifest.h:128-138` não tem); `style.icons`, enumeração fechada dos conjuntos de ícones embarcados (uma tabela só, com teste que a confere contra os recursos). Os papéis de cor que já existem bastam; se faltar papel para algo que as folhas antigas pintavam (seleção, cabeçalho, rolagem, desabilitado), entra papel novo com padrão derivado (seção 10), nunca folha por tema.
2. **Clássico:** `ui.options.colors` com `system` (padrão: cores e claro/escuro do sistema, ícones `colorful`) e as seis antigas recriadas como dados (`default`, `default-colorful`, `dark`, `dark-colorful`, `midnight-blue`, `midnight-blue-colorful`; IDs com hífen, porque `ValidId` recusa `_`; a migração mapeia os nomes antigos), com as cores tiradas das folhas antigas e o conjunto de ícones de cada uma.
3. **Aplicação:** o estilo vem só do `StyleApplier` (paleta e folha parametrizada), na janela e nos diálogos; nenhum `dist/qt_themes/*/style.qss` é carregado, e as folhas e seus `.qrc` saem do build (os ícones ficam). "É escuro?" vem do estilo ativo (luminância do `surface`): `IsDarkTheme`, barra de título do Windows, cor de link e o `changeEvent` do Linux leem o tema ativo, não um nome.
4. **Migração, uma vez:** com `appearance_choice` vazio e o `theme` antigo presente, Clássico com `colors` correspondente, linha de log, e a chave antiga sai do `.ini`; valor desconhecido: log e `system`. `UISettings::values.theme`, `Theme` e `themes` saem.
5. **Configurar → UI** (o catálogo, a escolha atual e um retorno de aplicação entram pelo construtor de `ConfigureDialog` e `ConfigureUi`; o retorno usa `ChoiceForMode`, `Preview` e `Commit`/`Cancel`): sai o combo "Theme"; entram "Interface theme" e "Library theme", cada um com um combo por grupo de opções do pacote escolhido (rótulo do grupo, nomes das escolhas), refeitos ao trocar o pacote. Variantes da biblioteca ficam no Game List Mode e no menu de filtros. Aplica no OK/Apply por um caminho só no `ThemeHost` (persiste pelo `Committed`); falha mantém a escolha e avisa; Cancel não muda nada.
6. **Testes:** `icons` válido e inválido; Clássico com as sete escolhas; migração de cada valor antigo e de um inválido; ida e volta com opção; `dark` de cada escolha; diálogo refazendo os grupos; falha preservando; nenhuma folha antiga aberta; 100% e 150%. **Windows:** cada cor do Clássico ao lado da build anterior (aceite visual do usuário, não pixel a pixel).

O que derrubaria: recriação em dados visivelmente pior que a folha antiga num diálogo nativo. Aí entra papel de cor novo; a folha antiga não volta.

### 6.2 Parecer do diff de 5a, 5b e 6 sobre `d05725b` (revisor, 2026-11-30)

**Veredito:** 5b aprovada; 5a e 6 bloqueadas. [B] abertos: 5a-B1, 6-B1.

- **[B] 5a-B1:** a migração perde as cores de quem já tem escolha salva, sem linha de log (`AGENTS.md` 5.1). Evidência (verificado): `main_window.cpp` `ReadThemeChoice` (1038-1039) só migra com `appearance_choice` vazio; `qt_config.cpp` `SaveUIValues` (503-507) apaga `theme` sempre que há escolha. Toda build desde `0df51af` grava a escolha no `Committed`, e até a `4b` o Clássico mostrava a folha antiga por baixo (no Windows, `colorful_dark` por padrão). O `.ini` do usuário passa a Clássico `system` e a chave some calada. Valor v1 corrompido também conta como "não vazio". Fecha quando: escolha que não se lê (vazia ou `ParseChoice` com erro) migra como hoje; escolha lida com a interface no pacote alvo da migração (`ThemeChoice{}.ui_id`) sem `colors` ganha o `colors` mapeado; qualquer outra registra no log que a chave antiga foi descartada. A regra vira função pura em `choice.cpp`, com caso no `theme-manifest-harness` para os três ramos e a mutação que o derruba.
- **[B] 6-B1:** a guarda da pré-busca de ícones roda no agendamento, não na execução, e o pedido recusado deixa o slot preso. Evidência (verificado): `game_list.cpp` `ScheduleLegacyIcons` (955-964) confere `suspended_for_game` antes do `singleShot(0)`, não dentro dele; `RequestVisibleLegacyIcons` marca o slot (1069) e chama `Request` (1091), que suspenso retorna sem callback (`media_provider.cpp` 416-418); os slots são dois (`game_list.h` 302). Caminho: `OnExecuteProgram` → `ShutdownGame` → `OnEmulationStopped` → `ResumeAfterGame` agenda, e o `BootGame` seguinte suspende antes do timer. Com a biblioteca em janela separada (visível e desabilitada, `BootGame` só a esconde em janela única), os dois slots ficam presos e, depois do jogo, nenhum ícone novo carrega até mudar a demanda. Fecha quando: o lambda (ou `RequestVisibleLegacyIcons`) sai cedo com `suspended_for_game`, ou `ResumeAfterGame` chama `CancelLegacyIcons` antes de agendar. O teste segue a mesma deixa declarada da guarda (coleção do harness sem ícone), salvo se entrar entrada com ícone.
- **[D] 5a-D1:** no Linux, `default` agora usa o conjunto embutido, não o tema de ícones do sistema (`startup_icon_theme` saiu), e "é escuro?" vem da luminância da paleta, não de `QStyleHints::colorScheme`. Alternativa: se o Windows ou um Linux escuro mostrar folha estrutural clara, usar `colorScheme` quando o Qt souber.
- **[D] 5a-D2:** quem não tem `.ini` no Windows passa de Escuro colorido (o padrão antigo) a Clássico `system`. Isso segue o desenho, mas vale uma linha no aceite visual.
- **[D] 5b-D1:** o `Cancel` da prévia roda no destrutor do picker, com o `ConfigureDialog` no meio da destruição. Hoje é seguro (verificado): o `changeEvent` dele só trata `LanguageChange`. Alternativa: cancelar em `OnConfigure` logo depois do `exec` rejeitado.
- **[D] 5b-D2:** a pasta `.<id>.partial-<n>` que sobra de uma queda aparece como problema em todo início e nunca é limpa. Alternativa: apagar as `.partial-*` antigas ao começar uma cópia.
- **[D] 6-D1:** as pinturas contam só o viewport da coleção, não as folhas da composição (lacuna declarada). Isso basta para o A/B dizer se a biblioteca parou.
- **Fora do diff:** nada. Os `.qrc` em `dist/qt_themes/*` só apontam arquivos que existem (verificado, script de leitura). Nenhum leitor de `values.theme`, `IsDarkTheme`, `UISettings::themes` ou `theme_combobox` sobrou em `src/` (verificado, `grep`). Nenhum `if` por ID de tema ou de jogo: `MigrateLegacyTheme` mapeia nomes antigos como dado. Suspender e retomar são simétricos no boot cancelado, no `LoadROM` que falha (`SCOPE_EXIT`), no stop e no `OnExecuteProgram` (verificado).

**Rodou:** só leitura e script de conferência dos `.qrc`. **Não rodou:** harnesses e `msvc-check`, já rodados pelo planejador em `d05725b` (`validation-log.md`, 2026-11-30); sem mutação, porque os dois [B] saem da leitura.

### 6.3 Relato do delta 5a-B1 e 6-B1 (codador, 2026-11-30)

- **5a-B1** (`215b3866`): `DesktopTheme::MigrateAppearance` (`src/yuzu/theme/choice.cpp`), usada por
  `MainWindow::ReadThemeChoice`: escolha vazia ou ilegível migra (desconhecido vira Clássico, aviso); Clássico sem
  `colors` ganha as cores; outra escolha legível fica e o log diz que a chave antiga caiu; `theme` vazio não faz nada.
  Manifesto 503 → 510; mutações (pular o ramo do Clássico; tratar ilegível como legível) caem. Verificado.
- **6-B1** (`7b6f9133`): `GameList::RequestVisibleLegacyIcons` retorna cedo com `suspended_for_game`; a guarda do agendamento
  fica; `legacy_icon_update_queued` já era limpo no timer antes da chamada. **Sem teste:** as entradas do
  `qt-library-harness` não têm ícone, então nenhum pedido sai (caso tentado; passou com a mutação e saiu).
- `qt-library-harness` 10/2572 e 10/2586 (sem mudança), `qt-check` 25 ok, `msvc-check` 0. Não rodou: Windows.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.0 Overlay personalizável (rascunho do planejador, 2026-11-30; usuário, 2026-11-23 e 2026-11-30, com maquetes)

Depois de 1 a 6 rodarem 100% no Windows. Vem do `backlog.md` ("blocos plugáveis"). Maquetes do usuário: Neon (borda com brilho), Flat minimalista, Duas colunas compacto, Vidro.

- **Blocos com ID fechado**, cada um uma informação que o overlay já mede: cabeçalho (ativo, tempo), FPS (atual, mín., méd., máx.), tempo de quadro, gráfico, políticas, estatísticas, `1% low`, >40 ms/min, shaders, VRAM (com barra). O widget só desenha; o overlay continua dono das métricas e do significado (seção 2), na cadência de hoje, sem trabalho novo por quadro.
- **Posição** (usuário, 2026-11-30: "como já é, em cima da janela do jogo, ao lado, embaixo, qualquer lugar"): `over` (sobre o jogo, como hoje: âncora em canto ou borda com margem, ou posição livre arrastada e salva) e `dock` (ao lado, acima ou embaixo da área do jogo, ocupando espaço próprio; a imagem do jogo encolhe mantendo a proporção). O `dock` usa a mesma reserva de espaço da 6b (`gameSurface`, 4.0b).
- **Composição como dado:** lista ordenada de blocos visíveis, uma ou duas colunas, escala, fonte do pacote. Estilo: fundo com alfa, borda, raio, brilho pré-renderizado, cores por métrica. "Vidro" é translúcido com borda; desfoque em tempo real só como experimento medido (custa por quadro sobre o jogo).
- **A decidir no desenho fechado:** se o overlay é camada própria em Aparência ("Overlay", com as quatro maquetes como pacotes) ou parte do tema de interface; o que o jogador ajusta direto (liga e desliga bloco, posição) e onde isso fica salvo.
- **Custo:** desenha sobre o quadro do jogo, então A/B no Windows antes de ser padrão (orçamento de 3%); parte estática em cache, só o texto e o gráfico repintam.

### Entrega 4.0b Prova "Estúdio escuro" (planejador, 2026-11-19; maquete do usuário)

Maquete: barra superior com logo, abas (Library, Performance, Shader Engine, Settings) e chips de estado (`Vulkan 1.3`, `Docked 1440p`, `60 FPS`); grade de capas com cantos arredondados e foco com brilho em gradiente; busca com o atalho visível; painel lateral com arte, título, horas jogadas, botão Play em gradiente e três chaves por jogo; barra de status com volume, backend e um medidor de áudio. Serve de inspiração para o Estúdio da seção 1 do plano, não de modelo a copiar: o que se tira dela são as peças que faltam ao formato, abaixo; composição, cores e proporções do Estúdio são decididas na entrega 4.

Já cobre: `row`/`column`, `actions` (inclusive `settings` e `play`), `search`, `collection` `grid`, `details`, `image`, `text` (`title`, `playTime`), `radius`, cores e o menu da barra de status (9). Decidido, por entrega:

1. **Entrega 4:** `accentGradient` (duas cores) e `focusGlow` (raio em px lógicos, 0 desliga) em `style`; o brilho é pintado pelo delegate da coleção a partir de uma borda pré-renderizada por tamanho, sem efeito por quadro. `emphasis: "primary"` em `actions` para o botão principal. `search` mostra o atalho da janela, se houver.
2. **Entrega 7c:** folha `status` (só leitura) com campos fechados do registro de ajustes de 9: `backend`, `dockedMode`, `resolution`; `fps` só com jogo rodando (com a biblioteca visível em janela separada), oculto fora disso. Folha `setting` dentro de `details`, com escopo **do jogo selecionado** (perfil gráfico, add-ons ligados), pelas mesmas regras de escrita de 9; sem contexto de escrita inequívoco, desabilitada com o motivo. **Painel de desempenho na janela da biblioteca** (usuário, 2026-11-19, para o jogo em janela separada): `status` também aceita `frameTime`, `lowFps1` e `shaderBuilds`, lidos dos mesmos contadores do overlay e na mesma cadência do timer da barra de status (500 ms), sem trabalho novo por quadro; sem jogo, mostram "—"; com a biblioteca oculta, a leitura para. O overlay continua dono das métricas e do significado delas (2). E `panelLink` aceita `openAs: "inline"`, que monta as folhas do painel no próprio layout, para um bloco fixo de ajustes rápidos.

**Jogo dentro da composição** (usuário, 2026-11-19; entrega 6, classe contrato, porque mexe no dono da superfície de jogo da seção 2). Hoje a janela única troca o host inteiro pela superfície de jogo; o tema pode pedir que só uma região troque e o resto fique. Peças: folha `gameSurface` em `ui` (zero ou uma por layout; zero mantém a troca do host inteiro, o padrão) e `visibleWhen` em qualquer nó de `ui` (`idle`, `running` ou `always`, padrão `always`). Exemplo: um `stack` com `libraryHost` (`visibleWhen: idle`) e `gameSurface`; menu, desempenho e status em volta, `always`. Regras: a `MainWindow` continua dona da superfície e só a encaixa no espaço reservado pela composição; foco e controle vão ao jogo ao iniciar e voltam ao acionador ao parar (6); em tela cheia só o jogo aparece; tudo que fica visível durante o jogo para animações e só atualiza na cadência de 500 ms da barra de status. **Custo:** é o caminho do quadro do jogo, então antes de valer para um pacote oficial mede-se no Windows o tempo de quadro e o `1% low` com e sem painéis em volta, no mesmo jogo e save (`docs/measurement.md`); acima do orçamento de 3%, fica só para pacotes que o pedem, com o custo dito no guia.
3. **Abas:** `actions` com `presentation: "tabs"` em `ui`, cada item um `panelLink` (9) ou comando. "Performance" e "Shader Engine" não existem como página: viram painéis de ajustes declarados pelo pacote; uma página de métricas própria fica fora da v1.

Fora: o selo "Verified Playable" (não há base de compatibilidade, e o README promete que nunca haverá) e o medidor de áudio animado (decorativo, custa por quadro).

### Entrega 4.0c Prova "árvore neon" (planejador, 2026-11-19; maquete do usuário, só inspiração)

Maquete: a árvore do Clássico com cada pasta e cada jogo em cartão translúcido, borda em gradiente e brilho na seleção; linha do jogo com capa, título, ID na cor de destaque, tipo, tamanho e selo de tempo jogado; fundo com imagem; chips coloridos na barra de status (`VULKAN`, `BALANCED`, `DOCKED`, `BILINEAR`, `NO AA`, volume). A estrutura é a de hoje; muda só a pintura. Decidido:

1. **Entrega 4, delegate da coleção:** `rowFields` em `collection`, lista ordenada de campos fechados (`title`, `programId`, `fileType`, `size`, `playTime`, `icon`, `ordinal`, a posição visível na ordem ativa, a partir de 1; usuário, 2026-11-19, referência Winamp clássico), cada um com `line` (1 ou 2) e `align` (`start` ou `end`); `icon` aceita `size` (16 a 64 px lógicos, padrão 24), pedido ao provedor de mídia nesse tamanho físico, com o ícone padrão quando o jogo não tem; vale para `tree` e `list`, e o Clássico continua sendo os campos de linha de hoje. `cardRows` (booleano) pinta pasta e jogo como cartão com `radius`, `border` e o `focusGlow`/`accentGradient` de 4.0b.
2. **Entrega 3b, estilo:** cores com alfa (`#RRGGBBAA`) em `surface`, `surfaceAlt` e `border`; `background` em `ui.style` com `package:<caminho>` e `fit`, pintado uma vez por tamanho atrás da janela. Sem desfoque em tempo real: quem quer vidro fosco entrega a imagem já desfocada.
3. **Entrega 3b, barra de status:** os indicadores que já existem (renderizador, precisão da GPU, modo docked, filtro, AA, volume) ganham IDs públicos estáveis, e `style.statusChips` mapeia ID → cor da borda e do texto. Os botões, a ordem e o que fazem não mudam (9).

### Entrega 4.0d Prova "HUD" (planejador, 2026-11-19; maquete do usuário, só inspiração)

Maquete: menus e pastas em molduras de cantos cortados; cartões de jogo inclinados em perspectiva, cada um na cor da própria capa, com capa, tipo, tamanho, tempo jogado e ID dentro da moldura; fundo de circuito. Cabe com quatro peças, sem código por tema:

1. **Molduras de 9 fatias (3b e 4):** `frame` em `style` e por nó, com `package:<imagem>` e as quatro margens de corte; nos widgets Qt vira `border-image` do QSS (o Qt já fatia), nos cartões o delegate fatia uma vez por tamanho. Cantos cortados, marcas de HUD e brilho vêm desenhados na imagem.
2. **Cor por jogo (4):** `accentFrom: "cover"` tira a cor dominante da capa uma vez, na decodificação, e a guarda com a imagem; sem capa, vale `accent`. Contraste mínimo do texto sobre ela conferido pela luminância (10, "Estilo").
3. **Perspectiva no carrossel (4):** `tilt` (−45° a 45°, giro no eixo vertical) e `tiltStep` (quanto cada vizinho gira a mais). Pinta com `QTransform` projetivo sobre a imagem já pronta; com a seleção parada, o quadro fica em cache. Clique e foco usam o polígono transformado e a inversa da transformação, mantendo `indexAt` e `visualRect` coerentes com a pintura (6).
4. **Campos no cartão (4):** os mesmos `rowFields` de 4.0c dentro do cartão da grade e do carrossel.
5. **Tamanho fino (4; usuário, 2026-11-19):** `minSize` e `maxSize` (`[largura, altura]` em pixels lógicos, `0` sem limite) em qualquer nó de layout, opcionais; sem eles, vale o tamanho natural e o `grow`. Mínimo maior que o máximo vale o máximo, com linha de log e caminho JSON; a soma dos mínimos maior que a janela é resolvida pelo Qt e o log diz qual nó foi comprimido.

Fora da v1: o fundo animado ("chuva de caracteres"), que é o vídeo da 1.1; parado, é só `background`.

### 5b, 5c e 6 Desenho fechado: resto da Aparência, autoria e suspensão (planejador, 2026-11-30)

Pedido do usuário (2026-11-30): fazer a 5 e a 6 até onde der. Vêm depois da `5a`, na ordem 5b, 5c, 6; 5b e 5c não editam os mesmos arquivos. Classe: contrato (5b, 6); localizada (5c).

**5b, diálogo de Aparência** (aba UI da `5a`): (1) botão **Pré-visualizar**: aplica pelo `ThemeHost::Preview` sem salvar; fechar o diálogo sem OK/Apply chama `Cancel` e volta ao que estava (seções 3 e 7: prévia não sobrescreve preferência). (2) **Criar cópia editável** do pacote escolhido (embutido ou externo): ID livre `<id>-copy[-N]`, nome "<nome> (cópia)", grava numa pasta temporária em `themes/` e só renomeia para a final depois da escrita completa; recarrega o catálogo e seleciona a cópia; falha diz o motivo e não deixa pasta pela metade. (3) **Abrir pasta** do pacote externo escolhido (`QDesktopServices`); em embutido, desabilitado com dica. (4) Camada recuperada na abertura (pacote salvo sumiu ou foi recusado): linha na aba com o pacote, o motivo e "usando Clássico", lida do diagnóstico que já existe. (5) Teste das nove combinações de interface e biblioteca (3×3 embutidos) no `qt-library-harness`: cada uma aplica, mantém a seleção e não deixa widget órfão.

**5c, autoria por agentes** (seção 7, "Autoria por agentes"): (1) `vibeden --validate-theme <pasta>` tratado em `main.cpp` antes da janela, com `QCoreApplication` se o validador de imagem precisar; usa o mesmo leitor e a mesma validação de pacote do catálogo; uma linha por problema (`arquivo<TAB>caminho JSON<TAB>mensagem`), saída 0 sem problema, 1 com problema, 2 sem poder ler a pasta; mensagens dizem o valor aceito. (2) `description` e `examples` em cada campo de `docs/config/theme-v1.schema.json`, com o `schema_check` conferindo que nenhum campo fica sem. (3) `dist/themes/THEMES.md`, em inglês, curto, feito para colar num agente: vocabulário fechado, regras de recursos, o validador e três exemplos completos (a demonstração da seção 1, uma Vitrine, um Clássico com cores próprias), que o `theme-manifest-harness` extrai e valida. (4) O build instala `THEMES.md` e o esquema ao lado do executável.

**6, suspensão** (seção 6): (1) Em `BootGame`, antes da carga: `MediaProvider::Suspend` (existe, `media_provider.cpp:651`, sem chamador), parar as animações da rolagem e do carrossel (`game_list.cpp:1331`, `carousel.cpp:39`) e qualquer timer visual da biblioteca. (2) Em `OnEmulationStopped` e em falha ou cancelamento do boot: restaurar uma vez, mesmo com chamada repetida. (3) Janela separada com a biblioteca visível: a coleção fica estática, sem animação nem pré-busca durante o jogo, e desabilitada como já era (planejador, 2026-11-30: abrir outro jogo durante um jogo não é suportado). (4) Contadores baratos (pinturas da biblioteca, pedidos de mídia aceitos e descartados), escritos numa linha de log ao parar o jogo, para o Windows confirmar que param de subir. Fora desta rodada: `gameSurface` (jogo dentro da composição, 4.0b), que fica como 6b depois do A/B. **Windows:** A/B no mesmo build e save entre Clássico, Estúdio e Sala e a build anterior (mediana do quadro, `1% low`, >40 ms/min, memória parada), pelo método de `docs/measurement.md`.

<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.2 Desenho fechado: overlay personalizável (planejador, 2026-11-30; substitui o rascunho 8.0)

Pedido do usuário (2026-11-23 e 2026-11-30, quatro maquetes). Classe: **contrato** (camada nova, formato da escolha). Posição `dock` e métricas novas ficam para a 6b e a 8b.

1. **Camada `overlay` no pacote**, ao lado de `ui` e `library`: `blocks` (lista ordenada de IDs fechados: `header` (ativo e tempo), `fps` (atual, mín., méd., máx.), `frametime`, `graph`, `threads` (frente, trás, render, worker, fence, jogo), `tail` (`1% low` e >40 ms/min), `settling`, `shaders`, `vram` (com barra), `policies`, `stats`), `columns` (1 ou 2; com 2, `fps` e `frametime` lado a lado), `anchor` (`topLeft`, `top`, `topRight`, `left`, `right`, `bottomLeft`, `bottom`, `bottomRight`), `margin`, `scale` (0,5 a 2), `font`, e `style`: fundo (cor com alfa), borda (cor e largura), `radius`, `glow` (raio e cor, pré-renderizado por tamanho), `padding`, `gap`, cores de texto, de rótulo e por métrica (`fps`, `frametime`, `good`, `warn`, `bad`). Bloco desconhecido é erro com caminho JSON; número fora da faixa é corrigido com aviso (4.0e). Mesmo esquema, `THEMES.md` e validador.
2. **Escolha:** `ThemeChoice` ganha `overlay` (pacote, variante, opções); formato salvo v3 (`ovl=`, `ovlv=`, `ovlo=`), v2 lido e migrado com o overlay padrão, sem perda; teste de ida e volta pelo `.ini`.
3. **Pacotes embutidos:** `overlay-padrao` (o visual de hoje, padrão), `neon`, `flat`, `compacto` (duas colunas) e `vidro` (translúcido com borda, sem desfoque em tempo real). Aparência ganha o seletor "Overlay theme" com os grupos de opções; View → Themes ganha "Overlay ▸" com os pacotes, **Blocks ▸** (liga e desliga cada bloco; guardado como ajuste do jogador por pacote, por cima do que o pacote declara), **Position ▸** (as âncoras) e "Reset position".
4. **Desenho:** um `OverlayView` monta os blocos a partir dos dados; cada bloco pinta de um retrato imutável montado na cadência de hoje (o que o overlay já recebe: `setHostContext`, `setFrameTimes`, `PerfStatsResults`, linhas de thread), sem trabalho novo por quadro do jogo. O gráfico passa a ser polilinha pintada à mão (sai o Qt Charts do overlay). Parte estática (fundo, borda, brilho, rótulos) em cache por tamanho; só texto e gráfico repintam. Arrastar continua: a posição arrastada vira deslocamento relativo à âncora, salvo por pacote. O painel de políticas do canto usa o mesmo estilo do overlay ativo.
5. **O overlay continua dono das métricas** e do significado delas (seção 2); o pacote só escolhe quais mostrar e como.
6. **Testes:** manifesto (camada, blocos, faixas, erros), escolha v3 e migração da v2, harness Qt com a ordem dos blocos, as duas colunas, as âncoras, os blocos ocultos pelo jogador e os cinco embutidos válidos; o visual é do usuário. **Custo:** A/B no Windows de `overlay-padrao` contra a build anterior com o overlay ligado (orçamento de 3%), por trocar o Qt Charts e a pintura.

### 8.3 Relato: overlay personalizável (codador, 2026-11-30; `e77e87dd..22c2dc9a`)

```text
Item: 8. Commits: `e77e87dd..22c2dc9a` (7 commits do codador; os de docs do planejador no meio). Relato: `desenho-tecnico-ui-temas.md` 8.3.
Harnesses: theme-manifest: 531 → 595 asserções; schema_check 302 → 380 casos (240 campos anotados, 80 valores no THEMES.md); qt-library: 13/2982 e 13/2996 → 14/3069 (100%) e 14/3083 (150%).
Mutações: 28 de 28 derrubadas por asserção (camada 6, escolha 5, SameWindowLayers 1, Qt 16 em overlay.cpp, overlay_view.cpp, appearance_picker.cpp e catalog.cpp); 2 tentativas inválidas refeitas (uma sem efeito, uma que não compilava).
msvc-check: 20 arquivos, 9 conferidos, 11 Qt não conferidos, 0 achados. qt-check `e77e87dd` 29 ok; `--all` 111 ok.
Não compilou na nuvem: nenhum (qt-check cobre `main_window.cpp`, `performance_overlay.cpp`, `overlay_view.cpp`).
Só o Windows confirma: visual dos cinco pacotes, menus Blocks e Position, arrasto e Reset position, painel de políticas no estilo; A/B de `overlay-padrao` contra `e77e87dd` com o overlay ligado.
Custo esperado: só a thread da UI na cadência das estatísticas (sem trabalho por quadro do jogo); falta o A/B (3%).
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- Formato salvo: `v3|ui=…|uiv=|uio=|lib=…|libv=|libo=|ovl=overlay-padrao|ovlv=|ovlo=`; v2 lido com `overlay-padrao` e uma linha de log; v1 recusado.
- Ajustes do jogador: `UISettings::overlay_hidden_blocks` (`neon=vram|overlay-padrao=graph+threads`) e `overlay_positions` (`neon=topRight,12,-30`; âncora vazia = a do pacote); entrada ilegível sai do ajuste com uma linha de log na abertura.
- Vocabulário acrescentado: cor `graph` (fundo do gráfico, padrão `#000000` como o Qt Charts); `header` é o tempo ligado ("up mm:ss") e `stats` a seleção de estatísticas (a linha "stats | up" de antes virou dois blocos); variantes e grupos de opções do overlay como nas outras camadas, sem dois grupos no mesmo campo.
- Níveis `good`/`warn`/`bad` (o overlay decide): cauda ruim com `1% low` < 25, aviso com >40 ms/min ≥ 1; `settled` bom, o resto aviso; VRAM aviso a 75% e ruim a 90%.
- Troca só do overlay não reconstrói a janela (`ThemeHost::SetOverlay`); pacote de overlay que não resolve na abertura cai no `overlay-padrao` sem salvar, com log; se o próprio falhar, todos os blocos.
- Sai `performance_overlay.ui` e o Qt Charts do build (`CMakeLists.txt` e o link do `yuzu`); a largura de 225 px vira 300 px com duas colunas; o texto quebra na largura e a altura só cresce enquanto aparece.
- `path_lint` do `theme-manifest-harness` já falhava antes (`library_metadata.cpp`, da `5d`); não é desta entrega.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 5d Desenho curto: menu Themes e editor de metadados (planejador, 2026-11-30; pedido do usuário na build `2a2d372`)

Classe: localizada. Testes leves (`plan.md` 4, "mudança pequena e visual").

1. **View → Themes**, primeiro item, antes de Fullscreen: submenus Interface e Library (pacotes do catálogo que declaram a camada, o atual marcado), os grupos de opções e as variantes da biblioteca do pacote ativo (Clássico: árvore, grade e carrossel), Reload Theme e "Appearance settings…" (abre Configurar na aba UI). Aplica pelo mesmo caminho do `AppearancePicker`, sem segunda lógica. Saem do View: Reload Theme solto, Game List Mode, Game Icon Size e Show Game Name; os dois últimos vão para o grupo Game List de Configurar → UI.
2. **Edit Metadata…** no menu de contexto do jogo: título, descrição, ícone e capa (PNG ou JPEG, validados pelo mesmo decodificador do catálogo); destino "esta cópia" (`vibeden-game.json` ao lado do arquivo listado) ou "todas as cópias do ID" (`library-metadata/<ID>/metadata.json`; sem ID, só a cópia); imagens copiadas ao lado do JSON (ícone) e para `media/<ID>/cover.*` (capa); gravação atômica (temporário e renomear); campo vazio apaga o campo; a lista se atualiza só para a entrada. Formato e precedência: "Metadados locais da biblioteca" (este doc) e 4.2.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 6b Desenho fechado: o jogo dentro da composição (planejador, 2026-11-30; usuário, 2026-11-19 e 2026-11-30)

Classe: **contrato** (dono da superfície do jogo, foco, tela cheia). Pré-requisito do EmuAmp (`8.1c`). Hoje, em janela única, o jogo entra no layout principal e a composição inteira some (`main_window.cpp:3822-3826`, `LibrarySurface()->hide()`); a troca de modo já reencaixa o `render_window` com a emulação rodando.

1. **Folhas e chave novas em `ui`:** `gameSurface` (zero ou uma por layout; mais de uma é erro) e `overlay` (o overlay da 8 encaixado no layout, com os blocos e o estilo da camada `overlay`; zero ou uma). `visibleWhen` em qualquer nó de `ui`: `idle`, `running` ou `always` (padrão). Sem `gameSurface`, nada muda: a troca do host inteiro continua.
2. **Ciclo:** a `MainWindow` continua dona do `render_window`. Ao iniciar o jogo em janela única, se o layout ativo tem `gameSurface`, o `render_window` vai para essa vaga em vez de para o layout principal, a composição fica visível e os nós `idle`/`running` trocam de visibilidade; ao parar (e em falha ou cancelamento do boot), o inverso, uma vez só, junto da suspensão da 6. Foco e controle vão ao jogo ao iniciar e voltam ao acionador ao parar. Janela separada: a vaga fica vazia (`visibleWhen` ainda vale). Trocar de tema com o jogo rodando reencaixa o `render_window` na vaga nova ou no layout principal.
3. **Tela cheia:** só o jogo; a composição some e volta ao sair, com a mesma geometria.
4. **Overlay encaixado:** com a folha `overlay` no layout ativo, o overlay flutuante não aparece; "Show Performance Overlay" liga e desliga os dois. Mesma cadência e retrato da 8.
5. **Limite declarado:** nada de Qt pode ficar por cima da superfície do jogo (é janela nativa e cobre o que estiver em cima): `stack` com `gameSurface` e outro filho é erro com caminho JSON. Barra flutuante sobre o jogo, quando vier, é janela própria (como no Fritchii).
6. **Custo:** caminho do quadro do jogo. Painéis em volta não animam e só atualizam na cadência de 500 ms; A/B no Windows, mesmo jogo e save, com e sem painéis (orçamento de 3%); acima disso, o custo vai dito no `THEMES.md`.
7. **Testes:** manifesto (cardinalidade, `visibleWhen`, `stack` proibido); harness Qt com um `QWidget` no papel do `render_window`: entra e sai da vaga, visibilidades por estado, reencaixe na troca de tema, ida e volta da tela cheia, boot cancelado. Visual e custo no Windows.

### 6b.1 Relato: jogo dentro da composição (codador, 2026-11-30; `b28a60cb..def0e8f7`)

```text
Item: 6b (1 a 7). Commits: `b28a60cb`, `79fdd06f`, `1c64c28b`, `00c3cd8c`, `83a824ff`, `def0e8f7`. Relato: `desenho-tecnico-ui-temas.md` 6b.1.
Harnesses: theme-manifest 595 → 617 asserções; schema_check 380 → 412 casos (266 campos anotados, 85 valores no THEMES.md); path_lint 42 arquivos limpos; qt-library 14/3069 e 14/3083 → 15/3149 (100%) e 15/3163 (150%).
Mutações: 18 de 20 derrubadas (manifesto 5: cardinalidade, stack direto e aninhado, visibleWhen fora da ui, valor `running`; Qt 13: plano, visibilidade na mudança, mostrar composição, foco de volta só com vaga usada, idempotência, acompanhantes, registro e regra do `visibleWhen`, aplicação na troca, resgate, sinal da troca, recorte do overlay). 2 equivalentes: `setParent(slot)` sem flags (o Qt já tira o tipo de janela) e o retorno antecipado de `PlaceOverlay` já flutuante (refazer dá o mesmo estado).
msvc-check `bd8aba47`: 14 arquivos, 4 conferidos, 10 Qt não conferidos, 0 achados. qt-check `bd8aba47` 29 ok; `--all` 112 ok.
Não compilou na nuvem: nenhum (qt-check cobre `main_window.cpp`, `performance_overlay.cpp`, `game_surface.cpp`).
Só o Windows confirma: jogo na vaga (imagem, entrada, foco), overlay encaixado, tela cheia ida e volta, troca de tema com o jogo rodando, janela separada; A/B com e sem painéis (3%).
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- Helper: `game_surface.h` (`PlanGameSurface`, `GameSurfaceHost`, `PlaceOverlay`); `MainWindow::PlaceGameSurface` e `PlacePerformanceOverlay` só leem o estado e chamam. Pontos: `BootGame` (lembra o acionador; `PlaceGameSurface(true)` no lugar do `LibrarySurface()->hide()`; o `SCOPE_EXIT` da 6 desfaz no boot cancelado), `OnEmulationStopped`, `ToggleWindowMode`, `ShowFullscreen`/`HideFullscreen`, `ThemeHost::CompositionSwapped` (conexão direta, antes de a composição velha sair).
- A tela de carga vai junto com o jogo para a vaga (senão apareceria ao lado da composição). Janela separada: a composição não é mostrada pelo plano (`Keep`); `ToggleWindowMode` mostra como antes.
- Overlay encaixado só enquanto a composição aparece; tela cheia e composição oculta (layout sem `gameSurface`) voltam ao flutuante. Na vaga, centrado no tamanho dele (sem esticar), sem arrasto nem âncora.
- Rede de segurança: o que ficar numa vaga velha depois do sinal sai oculto para fora dela, com `LOG_ERROR`, em vez de morrer com a composição.
- Recorte da D1: 48 px do painel ficam dentro da área do jogo e da `availableGeometry` da tela; o deslocamento salvo não muda.
- Esquema: `visibleWhen` também nos patches (o leitor já aceitava). Pacote de teste `tools/theme-manifest-harness/fixtures/painel-jogo.json` (não é embutido).
- Risco a olhar no Windows: o `RenderWidget` é `WA_NativeWindow`; na vaga, os ancestrais (e irmãos) da composição podem virar janelas nativas, como hoje o `centralwidget`. Se o fundo translúcido dos painéis ou o fundo da janela falharem com o jogo rodando, é isso (`bootmanager.cpp:81`).
- `gameSurface` com `visibleWhen: idle` (ou dentro de nó assim) esconde o jogo rodando; o leitor não recusa. Deixa declarada.

### 8b Rascunho: métricas novas no overlay (planejador, 2026-11-30; pesquisa no Fritchii v6.5 `15345d1`)

O que o overlay do Fritchii mostra e nós não: RAM usada e livre (`GetProcessMemoryInfo` e `GlobalMemoryStatusEx`; nós já chamamos o segundo em `common/memory_detect.cpp`), CPU % do processo (tempo de CPU sobre tempo de parede vezes núcleos lógicos), VRAM livre (orçamento menos uso; nós já temos os dois por `VK_EXT_memory_budget`, em qualquer plataforma), GPU ms e % ocupada (dois timestamps por submissão num anel de 256, lidos sem espera; é o único com custo por submissão) e "Capped / Limited by" (aritmética sobre as parcelas). O nosso já é melhor em `1% low` e >40 ms/min (o "low" dele é o mínimo de 30 médias de 500 ms) e nas linhas de thread com o giro descontado.

- **Entram como blocos novos (`ram`, `cpu`, `vramFree`)**, lidos na cadência de 500 ms na thread da UI, com Linux por `/proc` e `getrusage`; custo: uma chamada de SO cada.
- **GPU ocupada:** experimento barato (4.1, "Experimento de desempenho"), atrás de chave, desligado; só vira bloco se o A/B mostrar custo dentro do orçamento com o overlay ligado e zero com ele desligado.
- **"Limitado por":** depois da GPU ocupada; o alvo vem do limite de velocidade e da taxa do jogo, nunca de ajuste por título (o do Fritchii usa o `oot_30fps`, do Ocarina).
- **Fora:** os padrões do Fritchii ligados ao ID do Ocarina (herói da biblioteca, cache de shaders, alvo do gráfico): proibidos aqui (`AGENTS.md` 4).

### 8.1c Prova principal "EmuAmp" (planejador, 2026-11-30; maquete final do usuário: "agora sim")

Vem logo depois da 8 e da 6b, antes das outras provas. A maquete é inspiração, não cópia (usuário): parecido ou igual com ajustes; a faixa dos painéis de cima tem cerca de 4 vezes a altura da barra de status, não mais (o jogo fica com o resto). Pacote `emuamp`: painel de controles (visor de cristal líquido com nome, tempo ativo e jogo; LOAD, FULL, RESET, CLOSE), monitor de desempenho (gráfico, FPS, tempo de quadro, MEM, RAM), tela do jogo num painel com moldura, barra inferior (SETTINGS, chips, INPUT com controle e bateria, VRAM e FPS, relógio). Arte e fonte próprias (script nosso; fontes OFL, como DSEG7 nos dígitos), sem recurso de skin de terceiros.

- **Botões → comandos:** LOAD `open-file` e SETTINGS `settings` (existem); FULL `fullscreen`, RESET `restart`, CLOSE `stop` (novos, ligados às ações da `MainWindow`, habilitação seguindo a ação); "_" e "×" de cada painel → `panel-toggle:<id>` (recolhe e esconde o painel, guardado como ajuste do jogador).
- **Peças novas:** 6b (`gameSurface`, `visibleWhen`, folha `overlay`); comandos acima; folha `status` (7c) com `gameTitle`, `activeTime`, `buildName` (no lugar do "v2.8"), `backend`, `dockedMode`, `scale`, `fps`, `vram`, `clock`, `controller` e `battery` (níveis em barras; % quando o SDL der número; evento do SDL, `sdl_driver.cpp:500,619`); MEM = memória do processo e RAM = livre no sistema (8b).
- **Indicador de shaders** (usuário, 2026-11-30, com maquete de LED): campo `shaderState` do `status`, peça geral, em ordem de prioridade: `stall` (vermelho: a thread do Vulkan esperou um pipeline compilar antes de um draw ou dispatch nos últimos 500 ms; eventos `GraphicsWait`/`ComputeWait` de `shader_build_stats.h`, hoje contados só com estatísticas ligadas, então ganham um contador sempre ligado só no ponto da espera, caminho já lento; custo dito, 5.10), `compiling N` (laranja: `ShaderNotify::ShadersBuilding()`, existe), `cache N` (verde: durante e logo depois da carga do cache em disco, com o total carregado; acerto de cache do driver não é observável) e `idle` (apagado). Texto por estado vem do pacote.
- **Tela pequena:** com a faixa limitada a ~4× a barra de status (`maxSize`), o breakpoint por altura só entra se ainda faltar espaço para o jogo.
- **Papel:** visual nostálgico, inspirado no Winamp (usuário: quase todo mundo joga em tela cheia). O que ele pedir de novo entra sem receio, como peça geral do formato que outros temas reusam (nunca código por tema). O que conta para custo é a tela cheia ficar igual (só o jogo, 6b item 3); em janela, o custo dos painéis é medido uma vez e dito no `THEMES.md`.
- **Aceite:** passa no `--validate-theme`; print ao lado da maquete; botões por mouse e controle; sem jogo, a biblioteca ocupa o painel da tela.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.4 Desenho fechado: peças do EmuAmp (planejador, 2026-11-30)

Peças gerais do formato que o `8.1c` pede; qualquer tema as usa. Classe: **contrato**. O pacote `emuamp` vem depois, em entrega própria.

1. **Comandos** (`commands.h`, mesmo registro, habilitação seguindo a ação da `MainWindow`): `fullscreen`, `restart`, `stop`, `pause-toggle`, `speed-toggle` (limite de velocidade), `screenshot`, `mute-toggle`; e `panel-toggle:<id>`, que recolhe e mostra um nó `panel` do layout (estado guardado como ajuste do jogador por pacote, como os blocos do overlay).
2. **Nó `panel`** em `ui`: filhos, `title` (texto do pacote), `frame` e estilo da barra de título, `collapsible` e `closable` (botões "_" e "×" na barra, que disparam `panel-toggle`). Recolhido mostra só a barra; fechado some e volta por View → Themes → Panels ▸. `maxSize` limita a altura (a faixa de cima do EmuAmp, ~4 barras de status).
3. **Folha `status`** (a 7c, adiantada): `field` fechado: `gameTitle`, `activeTime`, `buildName`, `backend`, `dockedMode`, `scale`, `resolution`, `fps`, `frameTime`, `speed`, `vram`, `vramFree`, `ram` (memória do processo), `ramFree` (livre no sistema), `cpu` (% do processo), `clock`, `controller`, `battery`, `shaderState`; `label` opcional; sem jogo, "—". Um retrato montado na cadência de 500 ms da barra de status, das mesmas fontes que ela já lê, só com a janela visível; nada por quadro do jogo.
4. **Métricas da 8b:** amostrador barato na thread da UI a cada 500 ms (Windows: `GetProcessMemoryInfo`, `GlobalMemoryStatusEx`, `GetProcessTimes`; Linux: `/proc/self/statm`, `sysinfo`, `getrusage`); também viram blocos `ram`, `ramFree`, `cpu`, `vramFree` do overlay.
5. **`shaderState`:** estados `stall`, `compiling`, `cache`, `idle`, com texto e cor por estado vindos do pacote e um LED pintado; `stall` lê um contador novo sempre ligado, posto só no ponto da espera (`GraphicsWait`/`ComputeWait`), relaxado (custo dito, 5.10); `cache` vale durante a carga do cache em disco e alguns segundos depois.
6. **`controller` e `battery`:** do controle emulado do jogador 1 (`EmulatedController`, tipo e nome; `GetBatteryValues`, por evento do SDL). Bateria em barras; % quando o SDL der número; teclado quando não houver controle.
7. **Testes:** manifesto (comandos, `panel`, `status`, estados); harness Qt com o retrato do `status` alimentado à mão, `panel-toggle` e persistência, LED por estado; amostrador como função pura sobre leituras injetadas. Visual no Windows.

### 8.5 Relato: peças do EmuAmp (codador, 2026-11-30; `c425a599..3257957a`)

```text
Item: 8.4 (1 a 7). Commits: `c425a599` (comandos), `49ec0766` (panel), `f87ba5ff` (contador de espera), `a2711bd2` (amostradores e blocos), `3257957a` (status e LED).
Harnesses: theme-manifest 628 → 719; schema_check 412 → 494; path_lint 43 → 53 arquivos; qt-library 15/3159 e 15/3173 → 16/3254 (100%) e 16/3268 (150%); frame-stats `[shader-build-stats]` O2 e TSan, 12 casos.
Mutações: 18 derrubadas (manifesto 11, frame-stats 1, Qt 6); 1 sobreviveu (barras da bateria) e o teste foi reforçado até derrubá-la.
msvc-check `be500b6e`: 31 arquivos, 14 conferidos, 17 Qt não conferidos, 0 achados (os `vk_*_pipeline.cpp` conferidos). qt-check `be500b6e` 35 ok; `--all` 117 ok.
Só o Windows confirma: visual dos painéis e do LED, bateria do controle, `GetProcessMemoryInfo`/`GetProcessTimes`, custo.
Parei por: fim da entrega.
```

- IDs: comandos `fullscreen`, `restart`, `stop`, `pause-toggle`, `speed-toggle`, `screenshot`, `mute-toggle`, `panel-toggle:<id>`; nós `panel` e `status`; blocos `ram`, `ramFree`, `cpu`, `vramFree` (fora do `overlay-padrao`); ajuste `theme_panel_states`.
- Lacunas decididas: `panel` e `status` só na camada UI; `panel-toggle` precisa nomear um `panel` do mesmo layout; painel com "_" ou "×" não guarda `gameSurface` nem `libraryHost`; botões desligados por padrão. Recolhido mostra só a barra (sem barra, some). `activeTime` desde o boot; `resolution` é a base × escala; janela do `stall` = desde a atualização anterior; `cache` acende no estágio Build e fica 5 s.
- Desvio (contrato, não feito): % da bateria. O SDL dá o número, mas `sdl_driver.cpp:321` o converte em nível antes do `hid_core`; levar o % pede mudar `Common::Input::BatteryStatus`. Fica em barras. `controller` é o tipo do controle emulado ou Keyboard (o `hid_core` não guarda o nome do dispositivo).
- Linux: livre = `freeram + bufferram` (cache de página conta como usado), abaixo do "disponível" do Windows.
- Contador de espera: um `fetch_add` relaxado só no caminho em que o worker achou o pipeline por compilar (já trava e espera); pipeline pronto não passa ali.
- Pacote de teste: `tools/theme-manifest-harness/fixtures/pecas-emuamp.json`.
- Revisão (2026-11-30, rodada única): aprovado, sem [B]. Contador fora do caminho do pipeline pronto (`vk_graphics_pipeline.cpp:3103`, `vk_compute_pipeline.cpp:318`); `ReadHost` do Windows lido, não compilado. [D] ao `backlog.md`: `find(...)->second` sem conferir o fim e controle lido da UI sem trava (os dois no padrão da barra de status). Retirado: "submenu Panels velho" (é refeito a cada `aboutToShow`, `main_window.cpp:1906`).

### 8.1 Prova "Fritchii" (planejador, 2026-11-30; pedido do usuário, com prints do Fritchii v6.5)

Depois de 1 a 6 rodarem 100% e com a 8 entregue. Teste de flexibilidade do formato: um pacote (`launcher-demo`, nome genérico, sem marca nem logo de terceiros) que refaz a biblioteca do Fritchii só com dados; o que não couber vira lacuna escrita aqui, não código por tema. Referência só de leitura: `xDarkWindx/xFritchx` (`main`), conferida antes (`AGENTS.md` 4).

- **Já cabe:** trilho de ícones à esquerda (`actions` com `presentation: iconButtons`); destaque com capa, título e Jogar (`details` com `image`, `text`, `actions` `play` em `emphasis: primary` e `accentGradient` lilás); faixa de capas com o título embaixo (`collection` `carousel` plano com `rowFields`); barra de status com chips coloridos (`statusChips`).
- **Lacunas prováveis:** cartões "Todos os jogos" e "Adicionar pasta" no fim da faixa (hoje `add-directory` é comando, mas não cartão dentro da coleção; "todos os jogos" pede comando de trocar a variante); botões de links externos (Discord, doação), fora por não existir comando de abrir URL; barra flutuante de pausa, reiniciar, parar e tela cheia sobre o jogo (pede a 6b, `gameSurface` e `visibleWhen: running`, e comandos de emulação); overlay com RAM, CPU e GPU ocupada (pede a 8 e métricas que o overlay ainda não mede, com custo a medir).
- **Aceite:** o pacote passa no `--validate-theme`; print lado a lado com o Fritchii; lista final do que coube, do que virou peça do formato e do que ficou fora.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.7 Relato: pacote EmuAmp e peças de pele (codador, 2026-11-30; `85c0757..a3ae13b`)

```text
Item: 8.6 (1 a 6 e o pacote). Commits: `85c0757` (formato e fontes em embutido), `595392f` (looks, arte da barra, LED), `c18d863` (nativeStatusBar), `b6f9426` (camadas juntas), `87eca18` (C4458 da 8.4), `1140438` (pacote), `a3ae13b` (prévia).
Harnesses: theme-manifest 719 → 758; schema_check 494 → 542; path_lint 53 → 57 arquivos; qt-library 16/3254 e 16/3268 → 16/3436 (100%) e 16/3450 (150%).
Mutações: 25 derrubadas (manifesto 10, Qt 15); 2 sobreviveram de início (imagem de estado fora da lista do carregador; escolha do jogador sob o tema) e os testes foram reforçados até derrubá-las.
msvc-check `f299e42` 0 achados (24 arquivos, 6 conferidos, 18 Qt não conferidos); qt-check `f299e42` 35 ok. `--validate-theme`: cópia do `emuamp` com outro ID passa (verificado, `validate_cli.cpp`).
Só o Windows confirma: visual, botões por mouse e controle, tela cheia igual, custo em janela (vai ao `THEMES.md`).
Parei por: fim da entrega.
```

- Lacunas decididas: `nativeStatusBar` é chave da camada `ui` (não do nó); `align` recusado em `actions` (botão centraliza) e botões com `frame` no look dividem a largura; com `titleBar.frame`, título com fundo ou `align` ocupa só a largura do texto (4 px de ar sem `padding`); LED por imagem a 0,8 da linha; arte só em 1x no `qrc` (o @2x fica fora); MONITOR = overlay (FPS, quadro, gráfico em 2 colunas) + `status` `ram`, `ramFree`, `cpu` (os blocos do overlay não cabem na faixa de 112 px); sem breakpoint por altura (o jogo fica com mais da metade até ~280 px de janela).
- Surpresa (verificado): sob a folha de estilo da aplicação a fonte posta no pai não chega ao `QLabel` filho; o look põe fonte e cor no rótulo também. O mesmo vale para `library.style.font` (fonte de arquivo da camada Biblioteca não chega à lista; a prévia mostra a lista em Sans): não corrigido, fora da 8.6; não coube no `backlog.md` (teto de 16 KiB), fica para o planejador.
- Não coberto por harness: a ligação no `main_window.cpp` (menu View → Themes com `PickInterface`; `StatusBarGate` no swap, no `RestoreUIState` e no salvar). Só compilado (`qt-check`).
- Prévia: `THEME_PREVIEW_DIR` no harness Qt (`tools/README.md`).
- Revisão (2026-11-30, rodada única): `8.6-B1` o emulador caía em toda abertura: `RestoreUIState` (construtor) chamava a `StatusBarGate`, criada só depois, em `InitializeTheme`. Fechado em `49bef61d` (porta criada antes), conferido no código; não há harness da `MainWindow`. Leitura contra a lista `/we` do MSVC sem achado. Dois erros do MSVC escaparam neste lote (C4458 em `87eca18a`, C5233 em `f84a4104`): o `qt-check` passa a pegá-los com clang++ (`bbf58e5c`, mutante de cada um derrubado).


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.6 Desenho fechado: pacote EmuAmp e peças de pele (planejador, 2026-11-30; substitui o rascunho 8.1c)

Classe: **localizada** (peças de estilo no formato e um pacote). Usa a 6b e a 8.4. A maquete do usuário é inspiração (8.1c, no registro): faixa de cima com ~4× a altura da barra de status, o jogo com o resto; tela cheia igual (só o jogo).

Peças gerais (qualquer tema usa):
1. **`look`** em `status`, `actions` e `panel.titleBar`: `font` (família ou arquivo do pacote, validado como o `style.font`), `size` (pt, 6 a 48), `color`, `background`, `frame` (9-slice do pacote), `padding`, `align` (`left`, `center`, `right`); em `actions`, também `pressedFrame`. Cada arquivo de fonte carrega uma vez por camada aplicada e sai na troca, como a fonte da camada; fonte que não carrega dá `LOG_ERROR` e fica a da camada.
2. **Barra de título com arte:** `titleBar.frame` e `titleBar.glyphs` (`collapse`, `close`; imagens do pacote; sem elas, "_" e "×"). Com `frame`, o `background` pinta só atrás do título (as listras param no texto).
3. **LED por imagem:** `states.<estado>.image` no `shaderState`; sem imagem, o LED pintado.
4. **Barra de status própria:** `nativeStatusBar: false` no layout de `ui` esconde a barra de status da janela enquanto ele está ativo, sem mudar o ajuste do jogador ("Show Status Bar" desmarcado e desabilitado, com dica); trocar de tema devolve o ajuste. Padrão `true`.
5. **Pacote com várias camadas:** escolher a Interface de um pacote que também traz Biblioteca ou Overlay troca essas camadas junto, uma vez, na escolha (Configurar → UI e View → Themes); depois cada uma muda à parte. O log diz quais vieram juntas.
6. **Fonte em pacote embutido:** hoje recusada (`package.cpp:438`, "name an installed font family"). Passa a valer arquivo de fonte no `qrc`, conferido pela assinatura nos bytes do recurso (a mesma regra do `ValidateFontFile`) e carregado pelo caminho `:/`; pacote distribuído não muda.

Pacote `emuamp` (`ui`, `library`, `overlay`; arte de `tools/theme-art/emuamp.py`; VT323 nos rótulos, DSEG7 nos dígitos):
- **Faixa de cima** (`row`, `maxSize` ~4 barras de status): painel "EMUAMP" (visor com `gameTitle`, `activeTime`, `buildName`; LOAD `open-file`, FULL `fullscreen`, RESET `restart`, CLOSE `stop`) e painel "MONITOR" com a folha `overlay` (gráfico, FPS, tempo de quadro, `ram`, `ramFree`); os dois com "_" e "×".
- **Tela:** painel com a moldura `game-frame`, `gameSurface` e, sem jogo, `libraryHost` (`visibleWhen`); sem "_" nem "×".
- **Barra de baixo** (`nativeStatusBar: false`): SETTINGS `settings`; chips `backend`, `dockedMode`, `scale`, `resolution`; INPUT com `controller` e `battery`; `vram`, `fps`, `shaderState` com LED e `clock`.
- **Biblioteca:** lista estilo playlist (verde sobre preto; título e tempo jogado). **Overlay:** variante LCD dos blocos, escolhível também com outra interface.
- Tela pequena: breakpoint por altura só se o jogo ficar com menos da metade da janela.

Testes: manifesto (`look`, `glyphs`, `image` de estado, `nativeStatusBar`, fonte por arquivo e recusas); harness Qt (fonte do `look` aplicada e solta na troca, `pressedFrame`, barra nativa escondida e devolvida, camadas juntas, LED por imagem); o pacote passa no `--validate-theme`. **Prévia na nuvem:** captura offscreen da composição pelo harness Qt, sem jogo e com um `QWidget` no papel do jogo, mandada ao usuário antes do Windows. Windows: visual, botões por mouse e controle, tela cheia igual, custo em janela medido uma vez e dito no `THEMES.md`.

### 8.9 Desenho curto: ajustes visuais do EmuAmp (planejador, 2026-11-30; prévia de `a3ae13b`)

Classe: **localizada**. O que a prévia mostrou e o formato não dava:
1. **Rótulo por botão:** item de `actions` pode ser `{"command": …, "label": …}` (texto do pacote, até 24 bytes); a dica mostra o texto da ação. EmuAmp: LOAD, FULL, RESET, CLOSE, SETTINGS.
2. **Fonte da camada Biblioteca** (`library.style.font`, defeito anterior à 8.6): sob a folha de estilo da aplicação não chega à lista; vai também aos rótulos, como o look. A playlist sai em VT323.
3. **Campo sem valor recolhe:** a coluna da direita da playlist repete o título quando falta `playTime`; um `rowFields` sem valor fica vazio, nunca mostra outro campo.
4. **MONITOR sem vão:** o overlay encaixado ocupa a largura que sobra no painel (pacote ou `grow` da folha `overlay`).

Testes: manifesto (`label`, tamanho, item string ou objeto); harness Qt (rótulo e dica; fonte da Biblioteca no rótulo da lista; campo vazio). Prévia nova ao usuário.

### 8.10 Relato: ajustes visuais do EmuAmp (codador, 2026-11-30; `e7825d66..d38be431`)

```text
Item: 8.9 (1 a 6; 7 retirado pelo usuário). Commits: `e7825d66` (rótulo em `actions`), `7994714f` (fonte da Biblioteca), `337817ad` (campo vazio), `4225558e` (rótulos EmuAmp, MONITOR pelo conteúdo), `b277d350` (harness com os nomes em inglês de `4e2d2980`), `34931fdf` (overlay encaixado cabe na altura; mín/máx/méd quebra linha), `d38be431` (painel de políticas vazio não pinta).
Harnesses: theme-manifest 758 → 767; schema_check 542 → 550; path_lint 57; qt-library 16/3436 e 16/3450 → 16/3406 e 16/3420 sobre a `8.12` (16/3433 com a prévia).
Mutações: 2 derrubadas (sem encaixe na altura; sem quebra de linha). Painel de políticas: sem harness (precisa da `MainWindow`), só `qt-check`.
qt-check `f16a8925` 35 ok, mais `overlay_view.cpp` e `performance_overlay.cpp` ok; msvc-check `f16a8925` 0 achados.
Só o Windows confirma: MONITOR inteiro com jogo, painel de políticas sumido no perfil padrão.
Parei por: fim da entrega.
```

- Lacunas decididas: o gráfico cede a altura que falta e sai abaixo de 24 px (× escala); o `sizeHint` continua o natural, para o encaixe não realimentar o tamanho da vaga. Com política ou chave `EDEN_*` ativa, o painel de políticas aparece como antes (é o retrato do perfil). Item 7 (translucidez) não muda: o LCD opaco fica.
- Prévia: `emuamp-running-*.png` mostra o MONITOR com o gráfico inteiro e os números sem "...".

### 8.12 Desenho fechado: temas fora do executável (planejador, 2026-11-30; usuário: "tirando o padrão, é tudo dado fora do exe")

Classe: **contrato** (onde os pacotes moram e em que ordem se acham). Hoje oito pacotes estão no `themes.qrc`, dentro do executável.

1. **Embutidos só os padrões** (usuário, 2026-11-30): `classic` com as cores, e os overlays (`overlay-padrao`, `neon`, `flat`, `compacto`, `vidro`). São o recurso de recuperação; nada mais no `qrc`.
2. **Os oficiais viram dado distribuído:** `studio`, `lounge` e `emuamp` passam para `dist/themes/<id>/` e o build os copia ao lado do executável (`<pasta do exe>/themes/`), na compilação e na instalação. Carregam pelo mesmo caminho e com a mesma validação dos pacotes do jogador (imagens, fontes por arquivo, contenção de caminhos).
3. **Ordem:** `themes/` da configuração (do jogador, editável) e depois `<pasta do exe>/themes/` (enviado com o build). Mesmo ID nos dois: vale o do jogador, com linha de log dizendo qual e de onde. Duplicar um enviado copia para a configuração.
4. **Recuperação:** escolha salva que aponta para pacote que sumiu cai no padrão da camada pelo caminho de recuperação que já existe, com log.
5. **Sem legado:** a fonte em pacote embutido (8.6 item 6) sai, porque nenhum embutido a usa mais. Nenhum código conhece ID de pacote além dos embutidos.
6. **Montável só com o formato:** os oficiais são a prova de que o formato basta; o que um deles pedir vira peça geral (`plan.md` 4).

Testes: catálogo com as duas pastas (sobreposição, ausente, inválido numa e válido na outra); `--validate-theme` em cada pasta de `dist/themes/` no harness; a prévia lê o pacote da pasta distribuída. No Windows: os temas aparecem a partir do build, sem copiar nada à mão.

### 8.13 Relato: temas fora do executável (codador, 2026-11-30; `4e06eb28..32bfa3b1`)

```text
Item: 8.12 (1 a 5). Commits: `4e06eb28` (ordem de busca e sobreposição), `f9642f60` (Studio, Lounge e EmuAmp em `dist/themes/`, cópia no build e instalação), `32bfa3b1` (sai a fonte em embutido).
Harnesses: theme-manifest 758 → 770; schema_check 550; path_lint 57; qt-library 16/3402 (100%) e 16/3416 (150%).
Mutações: 4 derrubadas (manifesto): a enviada vence, sem sobreposição (os dois listados), pasta enviada ignorada, fonte de arquivo em embutido aceita.
msvc-check `96916858` 0 achados (7 arquivos, 4 conferidos, 3 Qt não conferidos); qt-check `96916858` 35 ok. `--validate-theme` em cada pasta de `dist/themes/` no harness Qt (verificado, `validate_cli.cpp`).
Só o Windows confirma: o CMake (lido duas vezes; o trecho rodou num projeto de teste com Ninja no Linux, cópia e instalação), os temas a partir de um build novo, a sobreposição por cópia na configuração.
Parei por: fim da entrega.
```

- Lacunas decididas: a lista de pastas de `dist/themes/` é lida na configuração do CMake (pasta nova pede reconfigurar); a cópia é `POST_BUILD`, então uma edição em `dist/themes/` só chega à pasta do build quando o executável religa, e pasta apagada no repositório fica na do build; no Linux a instalação vai a `bin/themes/`, ao lado do executável, como a busca pede. Ordem na lista: embutidos, enviados, do jogador; o enviado sobreposto sai e o do jogador fica no lugar dele. Pacote inválido numa pasta não esconde o válido na outra. Embutido que nomeia arquivo de fonte é recusado com o caminho JSON (não aceito em silêncio). "Abrir pasta" vale também para o enviado.
- Os PNG @2x do EmuAmp ficam: o emulador nunca os leu (fora do `qrc` e do `theme.json`), mas são saída de `tools/theme-art/emuamp.py` (byte a byte igual, conferido) e o `slices.json` os nomeia; 52 KB.
- Recuperação (item 4): o caminho que já existe (`ApplyWithLayerRecovery`, `LayerRecoveryNote`, linha de log em `main_window.cpp`), coberto pelo caso "gone" do harness Qt; nada novo.
- Fora do código: `choice.h` e `panel_state.h` citam `studio` e `emuamp` só como exemplo do formato em comentário.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4.2 Rascunho: prioridade das fontes de metadados (planejador, 2026-11-19; substituído pelo desenho fechado 8.16)

Rascunho do planejador, sem revisão. Três fontes, e o jogador decide a ordem; na falta de um campo numa fonte, vale a seguinte.

| Fonte | O que dá | Onde |
| --- | --- | --- |
| `manual` | o que o usuário escreveu | `vibeden-game.json` da cópia, depois `library-metadata/<ID>/metadata.json`, e `media/<ID>/` |
| `package` | título, editora e ícone do NACP (NUP, NSP, XCI, pasta extraída) | loader, como hoje |
| `scraper` | o que o buscador de 4.1, um fork ou um script gravou | `library-metadata/<ID>/scraped/` e `media/<ID>/scraped/` |

- **Ordem em dois grupos:** textos (`title`, `description`, `developer`, `publisher`, `genre`, `releaseDate`, `players`) e imagens (`icon`, `cover`, `screenshot`, `logo`, `fanart`). Padrão: textos `manual → package → scraper`, porque o título do NACP é o do jogo; imagens `manual → scraper → package`, porque o ícone do NACP é pequeno. ID e nome da pasta continuam no fim da cadeia de título, e o ícone padrão no fim da de imagem.
- **Onde se escolhe:** em Aparência, uma lista ordenável por grupo (global); a cópia pode fixar a sua ordem num campo `priority` de `vibeden-game.json`. Uma fonte pode ser desligada tirando-a da lista.
- **O que não muda:** boot e configuração por jogo usam o caminho e o ID da entrada; a ordem só muda o que a biblioteca mostra. Trocar a ordem não refaz a varredura, só a apresentação (seção 10, "Cursor e custo de aplicação").
- **Rastro:** o log da varredura diz a ordem efetiva e de onde ela veio (padrão, Aparência ou cópia), e Propriedades mostra de qual fonte veio cada campo.
- **Teste:** mesmo jogo com as três fontes diferentes em cada campo; cada ordem mostra a fonte certa; tirar o campo da primeira cai na segunda; ordem inválida no JSON é erro com caminho e volta ao padrão, com log.

Muda a precedência de "Metadados locais" (cópia > ID > loader): ela vira o padrão de textos, `manual → package`, com o `scraper` acrescentado no fim.

O rascunho de vídeo e efeitos da v1.1 está no [registro](history/desenho-tecnico-ui-temas-record.md).


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.1b Prova "lista com detalhes" (planejador, 2026-11-30; pedido do usuário, com print de um tema do EmulationStation)

Depois da 8.1 e da 4.2. Pacote `list-details-demo`, sem logo de sistema nem recurso do tema de origem: à esquerda a lista de títulos em fonte grande (o selecionado em `text`, os outros apagados); à direita a captura com a capa pequena sobreposta no canto, a sinopse e os metadados.

- **Já cabe:** `collection` `list` com `rowFields` `title`; `details` com `stack` de duas `image` (`screenshot` e `cover`, a segunda pequena e encostada no canto), `text` `description`.
- **Lacunas, a fechar na 4.2 ou como peça do formato:** campos `rating`, `genre`, `players`, `releaseDate`, `developer` e `publisher` em `text.field` (vêm das fontes da 4.2); folha `rating` em estrelas; ícone do pacote ao lado de um campo (`text` com `icon`); `rowFields` com tamanho de fonte e cor do item não selecionado.
- **Aceite:** passa no `--validate-theme`; um jogo com todos os metadados e outro só com título e ícone (os campos ausentes recolhem); print lado a lado com a referência.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.15 Relato: prova "launcher" (codador, 2026-12-01; `89404f7a..77f996ed`; desenho 8.8)

```text
Item: 8.8, cinco peças gerais e o pacote launcher-demo. Commits: `89404f7a` (look em text e rowFields), `6eb0bf5f` (library-variant), `91e0531c` (radius e artRadius), `c2ce2ae7` (cardSize; Lounge fit), `a7d78f5c` (campo icon = arte quadrada), `d2be6c98` (imagem sem fonte recolhe), `27c3b34b` (align vertical do text), `b9141033` (Lounge), `c6cbf63d` (fonte do look vence a folha da camada), `acd29c88` (prévia de variantes e overlay), `77f996ed` (pacote).
Harnesses: theme-manifest 798; schema_check 588; path_lint 57; qt-library 16/3579 (100%) e 16/3593 (150%), run.sh oficial.
Mutações: 19 derrubadas, 2 sobreviveram e o código saiu (agendar arte no resize já existia; tamanho guardado ao recolher era redundante).
qt-check `19415d33` 35 ok; msvc-check `19415d33` 0 achados.
Só o Windows confirma: launcher-demo e Lounge em 1280×720 e tela cheia; Inter Medium no título; ícones PNG no trilho e na faixa de controles; "All games"/"Home" salvam a variante.
Parei por: fim da entrega.
```

- **Dado:** `dist/themes/launcher-demo/` (trilho `panel` com moldura, faixa `visibleWhen: running`, destaque, faixa de ícones 72 px, variantes `home` e `grid`, overlay; Inter em duas instâncias estáticas, `fonts/SOURCES.md`); Lounge com `cardSize: fit`, título 26 pt que absorve o lugar do logo.
- **Código, geral:** `look` em `text` (`font`, `size`, `color`, `align`, este também `[horizontal, vertical]`) e em `rowFields` (`font`, `size`, `color`); comando `library-variant:<nome>` (só na biblioteca, nome checado com caminho JSON, salva como o menu); `image.radius` e `collection.artRadius`; `cardSize` (`fit` só no carrossel, ou largura da arte 32 a 512); `image` sem nenhuma fonte some com o espaço.
- **Lacunas decididas:** cantos da arte do cartão por `artRadius` (não pelo `radius` do estilo, para não mudar os pacotes atuais); um campo `icon` num cartão passa a ser a arte (antes ignorado em silêncio); voltar à base exige declará-la como variante (`"home": []`); `look` de `text` vai na folha do rótulo, porque a folha da raiz da biblioteca impunha a família; ícones em PNG (a build não tem o plugin SVG garantido).
- **Coube:** trilho, destaque com capa 200 e cantos 18, título 22 pt Medium, Jogar violeta, faixa de ícones com título, "All games"/"Add folder", grade com detalhes, cartão do overlay, paleta e raio 8, chips.
- **Virou peça:** os cinco itens da 8.8, o `align` vertical do `text` e o campo `icon` em cartões.
- **Ficou fora:** links e doação, janela de saves e limpar cache de shaders, menu GRAPHICS único, barra que some sobre o jogo, "low" de 30 amostras, estado marcado do trilho; nó espaçador (contornado na biblioteca com imagem transparente; na interface não há, e o trilho fica centrado na vertical); tamanho do ícone dos botões (16 px; a referência usa 22); ícone para `library-variant` (chaves de `icons` são IDs simples); `look` em `actions` da biblioteca (Jogar sem Medium).
- Prévia: `<id>-<variante>-*.png` e `<id>-overlay.png` no harness (`tools/README.md`).

### 8.14 Relato: tema Lounge (codador, 2026-12-01; `8aedca1c..ac9a022e`; pedido do usuário, print do Windows)

```text
Item: Lounge feio no print do usuário (faixa com caixa e barra, foco à esquerda, vizinhos miúdos, título sobre a borda, destaque vazio, sem fundo sem captura). Commits: `8aedca1c` (prévia de qualquer pacote), `6c005a0d` (cartão: sala para o brilho), `c8b3f82a` (carrossel: sem moldura, barra nem fundo), `ac9a022e` (dado do Lounge).
Harnesses: theme-manifest 771; schema_check 550; path_lint 57; qt-library 16/3465 (100%) e 16/3479 (150%), com 2 casos novos de verificação em `ExerciseDepthCarousel` e `ExerciseCardGlowRoom`.
Mutações: 3 derrubadas (cartão sem a sala do brilho; carrossel sem folha própria; carrossel sem a barra desligada).
qt-check `ffa3b0ec` 35 ok; msvc-check `ffa3b0ec` 0 achados (2 conferidos, 4 Qt não conferidos).
Só o Windows confirma: o Lounge com tamanho de ícone Grande (128) e Tamanho total (256) numa janela de 1280×720 e em tela cheia; o padrão (64) deixa a arte do cartão em 96×128 e o Lounge continua miúdo.
Parei por: fim da entrega.
```

- **Dado** (`dist/themes/lounge/theme.json`, nada de código por tema): `focusAnchor` 0,5; `neighborScale` 0,88 (era 0,85), `overlap` 0 (era 0,4), `tiltStep` fora (era 8), `visibleNeighbors` 4; o título do cartão não é mais coberto pelo vizinho; `focusGlow` 16 e `radius` 14, `surfaceAlt` e `border` escolhidos; fundo `["screenshot", "cover", "icon"]` (o jogo sempre tem ícone); destaque (`info`) com `maxSize` 760 de largura, logo `grow: 1` encostado embaixo (`align: ["start", "end"]`, sem teto de altura) para o texto ficar colado à faixa e o espaço que sobra ficar em cima, sobre o fundo; faixa `grow` 3 e destaque `grow` 2.
- **Código, só o que é defeito geral do formato** (todo tema com carrossel e `focusGlow` os teria): (a) `GameCarousel` ganha folha própria `border: none` (e `background: transparent` em profundidade), porque a regra `QAbstractItemView` da folha do tema (borda e fundo opacos, `style_apply.cpp`) o fechava numa caixa que escondia o fundo; em profundidade a barra horizontal também sai (a posição do foco substitui a rolagem). A faixa plana mantém a barra e o fundo da regra do tema. (b) `GameCard`: o corpo do cartão fica recuado do brilho também sem seleção, arte e título ficam no corpo, e o tamanho do cartão soma o brilho (`CardDecorCache::Get(..., glow_room)`, linhas da árvore e da lista não mudam).
- Lacunas decididas: o tamanho do cartão focado vem só de Configurar → UI → tamanho do ícone (largura da arte = máx(96, tamanho), 3:4); o formato não tem chave de tamanho de cartão, então o Lounge com o padrão 64 tem cartões pequenos e o "cartão focado grande" depende da configuração do jogador. Janela mais baixa que o cartão (256 em 720p) corta o cartão embaixo (`BaseSize` limita à altura da faixa, a arte não encolhe).
- Fora (peças gerais já desenhadas): título grande do destaque pede `look` em `text` da biblioteca (8.8 item 1); sem ele, o jogo sem logo mostra o título pequeno. A imagem do destaque não recolhe quando falta (a vaga do logo fica vazia em cima).
- Pré-existente neste ambiente: o binário incremental da prévia (`qtfast`) falha em `overlay.cpp:242` (também sem as mudanças); o `run.sh` oficial passa.
- Prévia: `THEME_PREVIEW_PACKAGE=<id>` (padrão `emuamp`) e `THEME_PREVIEW_ICON_SIZE=<n>` no harness Qt (`tools/README.md`); oito jogos com arte parcial e foco no meio, `lounge-idle-*.png` (com arte), `lounge-bare-*.png` (só ícone). O harness acrescenta o jogo "Sample" da própria fixture, então a lista tem nove.

### 8.8 Desenho fechado: prova "launcher" (planejador, 2026-11-30; substitui o rascunho 8.1)

Classe: **localizada** (duas peças pequenas do formato e um pacote). Usa a 6b, a 8.4 e a 8.6. Referência: tela inicial do Fritchii v6.5 (`15345d1`, `src/yuzu/fritchii/home.cpp`, `style.qss`, `game_controls.cpp`, `perf_overlay.cpp`), inventário em `findings.md` (tela inicial do Fritchii). Pacote `launcher-demo`: nome genérico, sem marca, logo, ícone ou link do Fritchii; ícones e arte nossos, fonte Inter (OFL) Regular e Medium por `look.font`.

Peças gerais:
1. **`look` em `text` da biblioteca** (`font`, `size`, `color`, `align`; mesma validação da 8.6): título grande no destaque (30 px, Medium). Vale também para `rowFields` (tamanho e cor do item não selecionado, lacuna da 8.1b).
2. **Comando `library-variant:<nome>`:** troca a variante ativa da camada `library` (a mesma escolha que Configurar → UI guarda em `libv`). Só em `actions` da camada `library`; o nome tem de existir nas variantes do pacote, senão erro com caminho JSON. Cobre o "Todos os jogos" e a volta.
3. **Cantos da imagem:** `image` respeita o `radius` do estilo; se hoje não respeita, ganha a chave `radius` (capa do destaque com 18, ícones da faixa com 12).
4. **Cartão do tamanho da faixa** (lacuna da 8.14): `collection` ganha `cardSize` (`fit`: a altura do cartão segue a da faixa e a arte encolhe junto; ou px); sem a chave, o tamanho de ícone do jogador, como hoje. O Lounge passa a usar `fit`.
5. **Imagem sem fonte recolhe** (lacuna da 8.14): `image` sem nenhuma das `sources` disponível não ocupa espaço (o logo ausente do Lounge deixa de ser um vão em cima do título).

Pacote:
- **`ui`:** trilho de 64 px à esquerda (`actions` `iconButtons`: `open-file`, `add-directory`, `settings`), `libraryHost` e `gameSurface`; com o jogo rodando, uma faixa `visibleWhen: running` acima do jogo com `pause-toggle`, `restart`, `stop`, `fullscreen` (no lugar da barra flutuante: nada fica sobre a superfície nativa, 6b item 5). Barra de status nativa mantida.
- **`library`**, variante `home` (padrão): destaque (capa 200×200, título, Jogar `emphasis: primary` violeta), faixa de até 7 ícones de 72 px com o título embaixo (`carousel` plano, `visibleNeighbors` 7), e `actions` com `library-variant:grid` e `add-directory`. Variante `grid`: grade com detalhes e `library-variant:home`. O destaque segue o foco; nenhum padrão por ID (o Fritchii põe o Ocarina, proibido aqui).
- **`overlay`:** cartão escuro de cantos 16 com fps, tempo de quadro, gráfico violeta, `tail`, `ram`, `ramFree`, `vram`, `vramFree`.
- **Cores e medidas** do `style.qss` deles: fundo #111113, trilho #0c0c0e, elevado #1b1b1f, borda #2a2a30, texto #ececf1, apagado #9a9aa8, acento #a78bfa, sobre o acento #1c1433, raio 8.

Fora, com o motivo dito no `THEMES.md`: links externos e doação (marca; não existe comando de URL), janela de saves e "Delete Shader Cache" (recursos do fork), menu GRAPHICS único (mudança de menu, não de tema), barra que some sozinha sobre o jogo (superfície nativa), "low" de 30 amostras (o nosso `1% low` já é melhor), estado "marcado" do ícone do trilho.

Testes: manifesto (`look` em `text` e `rowFields`, `library-variant` válido, inexistente e fora da `library`); harness Qt (troca de variante pelo comando, `look` aplicado, raio da imagem); o pacote passa no `--validate-theme`. Prévia na nuvem pela captura da 8.6 (sem jogo, com jogo simulado, variante `grid`), mandada ao usuário para comparar com os prints do Fritchii.

Aceite: lista final do que coube, do que virou peça e do que ficou fora, no relato.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.18 Desenho fechado: prova "lista com detalhes" (planejador, 2026-12-01; substitui o rascunho 8.1b)

Classe: **localizada** (três peças pequenas do formato e um pacote). Usa a 8.8 (`look` em `text` e `rowFields`) e a 4.2 (`8.16`: campos `developer`, `publisher`, `genre`, `releaseDate`, `players`, `rating`). Referência: o print de um tema do EmulationStation que o usuário mandou; nada dele entra no pacote (logo de sistema, arte, fonte), só a ideia de layout.

Pacote `list-details-demo` em `dist/themes/`: biblioteca com a lista de títulos à esquerda (`collection` `list`, `rowFields` `title` com `look` grande e cor apagada para o item não selecionado) e, à direita, `details` com um `stack` (captura `screenshot`, `cover` como reserva, e por cima a capa pequena encostada no canto inferior direito), o título, uma linha de metadados e a sinopse. Cores e fonte próprias; a interface usa a do Clássico.

Peças gerais:
1. **`text.format: "stars"`** (só com `field: "rating"`): desenha `count` símbolos (3 a 10, padrão 5; fora da faixa, o limite mais próximo com log, como na 4.0e) em vez do texto `x/5` da 8.16; `glyphs` opcional `{full, half, empty}`, cada chave opcional com padrão `★`, nenhum e `☆`: sem `half`, arredonda para a estrela inteira mais próxima; com `half`, para a meia. Chave desconhecida em `glyphs` ou `format` em outro campo é erro com caminho JSON. A cor vem do `look`. **Portador** (fecha `8.18-B1`): `EntrySnapshot` ganha `std::optional<double> rating_value` (0 a 1) ao lado do texto, que `GameList::CurrentEntry` lê de um papel próprio gravado pelo worker junto do `RatingRole`; `TextLeaf` usa o número com `stars` e o texto sem ele; nada se reparseia.
2. **`text.icon`:** uma imagem `package:` desenhada à esquerda do texto, na altura da linha; recolhe junto do texto quando o campo falta. Arquivo ausente ou inválido segue a regra de recurso do pacote (recusa na carga, como as outras imagens `package:`).
3. **`text.prefix`:** texto fixo do pacote antes do valor (`"Players: "`), não traduzido, como os rótulos de `actions` (8.9 item 1); recolhe com o campo.

As três valem só no nó `text`; `rowFields` (`ReadRowField`) continua recusando chave desconhecida. O `icon` reaproveita `PackageRef` e o registro de `package_sources` das outras imagens `package:`.

Fora, com o motivo no `THEMES.md`: logo de sistema (o Vibeden tem uma plataforma só), vídeo (1.1), destaque animado da linha selecionada (o QSS da lista já marca a seleção).

Testes: esquema `theme-v1.schema.json` com as três chaves; manifesto (`format: "stars"` em `rating` e recusado em outro campo; `glyphs` com chave desconhecida recusado; `count` fora da faixa corrigido com log; as três chaves recusadas em `rowFields`; `icon` fora de `package:` recusado; `prefix` aceito); harness Qt (estrelas para 0, 0,5 e 1 com e sem `half`; `icon` e `prefix` recolhendo com o campo ausente); o pacote passa no `--validate-theme`.

Aceite: prévia na nuvem com um jogo com todos os metadados (gravados à mão em `scraped/` no fixture) e outro só com título e ícone, os campos ausentes recolhidos; mandada ao usuário lado a lado com o print de referência.

**Parecer (revisor, 2026-12-01):** um [B], `8.18-B1` (a estrela não tinha número), fechado pelo portador no item 1 (planejador, mesmo dia); as [D] de `rowFields`, faixa de `count`, `glyphs` parcial, esquema e `PackageRef` entraram no texto.

### 8.19 Relato: prova lista com detalhes (codador, 2026-12-01; `95f8619a..324f7994`)

```text
Item: 8.1b (desenho 8.18). Commits: `95f8619a..324f7994` (5 commits) + docs. Relato: `desenho-tecnico-ui-temas.md` 8.19.
Harnesses: qt-library-harness: 17 casos / 3807 e 3761 asserções, 1 build, 100% e 150% (`ExerciseTextFormat` novo; `--validate-theme` dos 5 pacotes de `dist/themes/`); theme-manifest-harness: 820 asserções, schema 610 casos, path_lint 57.
Mutações: 13 de 13 derrubadas por asserção (8 no leitor, 2 no esquema, 3 na folha e no portador); controle 0 de 1.
msvc-check: 0 achados (2 checked, 5 not checked: Qt). qt-check: 35 ok, 0 fail.
Não compilou na nuvem: nenhum.
Só o Windows confirma: o pacote em View → Themes → Library a 100% e 150%, estrelas e ícones nítidos, e a fonte de reserva do ★ no Windows.
Custo esperado: nenhum caminho por draw; por troca de seleção, a montagem do texto das estrelas e o prefixo.
Lacunas locais decididas: `count` e `glyphs` ficam no nó `text` e pedem `format`; glifo 1 a 16 bytes; prefixo até 64 bytes; ícone com 6 px de espaço.
Parei por: fim da entrega.
```

- Desvio: o "papel próprio" do portador é o `RatingRole` que já existe (`game_list_p.h`): o worker já grava ali o número de 0 a 1, e o texto `x/5` sai dele em `GameList::CurrentEntry`; um segundo papel com o mesmo número seria cópia (verificado).
- Prévia: o worker não roda no harness, então os seis campos do jogo com arte entram pelos mesmos papéis que o worker grava do `scraped/metadata.json`; o jogo só com ícone ficou também sem sinopse.
- Fonte: Barlow (OFL, google/fonts, estática, sem alteração); o ★ cai na fonte de reserva do sistema quando a família não tem o glifo.
- Prévias: `list-details-demo-idle-*` e `-bare-*` a 1280×720 e 1920×1080; no jogo sem metadados as duas linhas de campos somem, mas o espaço das linhas (com a imagem `space.png` que segura a sobra) fica.
- Reaproveitado: `PackageRef` e `package_sources` (ícone), `LookImage` (carga e nota), `ClampedNumber` (faixa de `count`), `LeafRow`/`RowTitled` e a prévia do harness.

### 8.16 Desenho fechado: prioridade das fontes de metadados (entrega 4.2; planejador, 2026-12-01; substitui o rascunho 4.2)

Classe: **contrato** (formato do `metadata.json` e precedência do catálogo). Rodada única de desenho, revisão do diff. Sem mudança para quem não tem arquivos `scraped/`: o padrão de textos repete a precedência de "Metadados locais" (cópia > ID > loader) e só acrescenta o `scraper` no fim; o de imagens põe o `scraper` entre o arquivo do usuário e o ícone do NACP, onde hoje não há nada.

**Fontes** (verificado: `FindLibraryMetadata` em `src/qt_common/game_list/library_metadata.cpp`, `BuildCandidates` em `src/yuzu/theme/media_provider.cpp`):

| Fonte | Textos | Imagens |
| --- | --- | --- |
| `manual` | `vibeden-game.json` da cópia, depois `library-metadata/<ID>/metadata.json` | `icon` do JSON; `media/<ID>/<fonte>.png\|jpg` |
| `package` | título e desenvolvedor do loader (NACP) | ícone do NACP |
| `scraper` | `library-metadata/<ID>/scraped/metadata.json` | `icon` desse JSON; `media/<ID>/scraped/<fonte>.png\|jpg` |

1. **Campos de texto novos** no `metadata.json` (as duas camadas, mesmo leitor): `developer`, `publisher`, `genre`, `releaseDate` (`AAAA`, `AAAA-MM` ou `AAAA-MM-DD`), `players` (texto curto, `"1-4"`), `rating` (número de 0 a 1). Campo com tipo ou forma errados é recusado sozinho e a cadeia segue; chave desconhecida não recusa o arquivo. Os dois dão **uma** linha de log por arquivo (caminho e chaves) e entram no contador do item 6, para não inundar o log numa biblioteca grande. O editor "Edit Metadata" continua com título, descrição, ícone e capa; os novos só por arquivo ou pelo buscador (4.1).
2. **`text.field` aceita os seis**, com o recolhimento que `description` já tem quando falta. `rating` sai como texto com uma casa decimal, `round(rating × 50) / 10` (0,9 → `4.5/5`; 1 → `5/5`, sem `.0`), até a folha de estrelas da 8.1b. O leitor e o esquema conhecem os nomes; nome desconhecido continua erro com caminho JSON.
3. **Ordem em dois grupos**, textos e imagens, cada um uma lista de fontes. Padrão: textos `manual, package, scraper`; imagens `manual, scraper, package`. Fonte fora da lista fica desligada; lista vazia deixa só o fim da cadeia (ID e nome da pasta para o título, ícone padrão para a imagem). Guardada em `UISettings` como texto (`"manual,package,scraper"`); nome desconhecido ou repetido é erro de log e vale o padrão.
4. **Onde se escolhe:** Configurar → UI, no grupo da lista de jogos, duas listas com arrastar para ordenar e caixa para ligar e desligar a fonte. Ao salvar, se a ordem mudou, a biblioteca refaz a varredura uma vez (`PopulateAsync`), com linha de log. Não guardar as três fontes por entrada para reordenar sem varredura: troca rara, e o caminho simples basta.
5. **Imagens:** `MediaProvider` recebe a ordem de imagens (como recebe a pasta de mídia) e `BuildCandidates` monta, para cada nome da cadeia do tema (`cover`, `screenshot`, `logo`, `icon`), os candidatos na ordem das fontes. A ordem do tema entre nomes não muda; a das fontes vale dentro de cada nome. Trocar a ordem esvazia a fila do provedor; o cache já separa as imagens pelo arquivo e fica.
6. **Rastro:** uma linha por varredura com as duas ordens e a origem (padrão ou ajuste) e, no fim, um contador por grupo de quantas entradas tiraram o título, a descrição e o ícone de cada fonte e do fim da cadeia.
7. **Portador por fonte** (fecha `8.16-B1`): o leitor devolve as camadas separadas (`manual`, com cópia sobre ID como hoje, e `scraper`), e o worker aplica a ordem de textos e grava no item só o valor escolhido de cada campo, com um papel por campo novo ao lado de `DescriptionRole` em `game_list_p.h`, que `leaves.cpp` lê. Imagens não se fundem no worker: `GameListIconSource` e `SelectedEntry` levam o ícone `manual` e o ícone `scraper` em campos próprios, ao lado dos bytes do NACP, e `BuildCandidates` os ordena pela ordem de imagens. O Clássico pede o ícone pelo mesmo caminho, então segue a ordem também.

Fora, com o motivo: `priority` por cópia em `vibeden-game.json` (ninguém pediu; entra se pedirem); Propriedades mostrando a fonte de cada campo (o log e o contador bastam por ora); `fanart` e vídeo (4.1 e 1.1); editar os campos novos no diálogo.

Testes: harness da biblioteca (`tools/qt-library-harness`) com o mesmo jogo nas três fontes, cada campo diferente: as três ordens de texto mostram a fonte certa; tirar o campo da primeira cai na segunda; fonte desligada é pulada; ordem inválida volta ao padrão com log; campo novo de tipo errado é recusado sozinho. Provedor: `cover` manual e `scraped` presentes, a ordem decide; só o NACP, o ícone dele vem. Manifesto: os seis campos em `text.field`; um nome inválido continua recusado. Mutantes só no que cobre o código tocado.

Aceite no Windows: um jogo com `scraped/metadata.json` e `media/<ID>/scraped/cover.png` escritos à mão aparece com eles; trocar a ordem em Configurar → UI muda o que a biblioteca mostra depois da varredura; o log mostra a linha da ordem e o contador.

**Parecer de desenho (revisor, 2026-12-01):** um [B], `8.16-B1` (faltava o portador por fonte), fechado pelo item 7 (planejador, mesmo dia); as [D] de log por arquivo, arredondamento do `rating` e cache entraram nos itens 1, 2 e 5.


### 8.17 Relato: prioridade das fontes de metadados (codador, 2026-12-01; `6b486c3d..d685455d`)

```text
Item: 4.2 (desenho 8.16). Commits: `6b486c3d..d685455d` (4 commits) + docs. Relato: `desenho-tecnico-ui-temas.md` 8.17.
Harnesses: qt-library-harness: 17 casos / 3694 e 3708 asserções (antes 16 / 3579 e 3593), 1 build, 100% e 150%; theme-manifest-harness: 805 asserções (antes 798), schema 600 casos (antes 588), path_lint 57.
Mutações: 17 de 17 derrubadas por asserção (15 em library_metadata, media_provider, game_list, leaves; 2 no manifesto); controle 0 de 1.
msvc-check: 0 achados (1 checked, 16 not checked: Qt). qt-check: 36 ok, mais worker.cpp, library_metadata.cpp e model.cpp ok.
Não compilou na nuvem: nenhum (configure_ui.ui só pelo uic local).
Só o Windows confirma: o aceite de 8.16 e as duas listas de Configurar → UI (arrastar, caixa, rescan).
Custo esperado: nenhum caminho por draw; por entrada da varredura, uma leitura a mais (`scraped/metadata.json`) e a cópia do NACP que o loader já tem.
Lacunas locais decididas: `none` guarda a lista vazia; `players` até 32 caracteres; contador conta o ícone pela primeira fonte presente.
Parei por: fim da entrega.
```

- Lista vazia: `Setting::LoadString("")` (`src/common/settings_setting.h`) devolve o padrão, então o texto vazio voltaria ao padrão no reinício; `none` é a lista vazia e texto vazio é inválido (erro e padrão).
- Desenvolvedor do pacote: `ReadControlData` do loader; títulos instalados na NAND/SD (`AddTitlesToGameList`) não dão desenvolvedor, porque o loader do NCA de programa não traz o NACP.
- Trocar a ordem de imagens não redesenha ícone já pintado no Clássico (`RequestVisibleLegacyIcons` pula pixmap do mesmo tamanho); vale a varredura que Configurar → UI pede. O teste segue esse caminho.
- O aviso por campo da leitura virou uma linha por arquivo (`refused fields [...]; unknown keys [...]`); o teste antigo de 2.3-D6 mudou para o formato novo.
- Reaproveitado: `RequestGameListUpdate` (o `ApplyConfiguration` já pedia varredura a cada aplicar), `CancelAll` do provedor, `LeafRow`/`TextFor` do harness.


<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 8.20 Desenho fechado: ajustes no tema, AA e volume (entrega 7a; planejador, 2026-12-01)

Classe: **contrato** (registro de ajustes, sincronização com os controles nativos). Rodada única de desenho, revisão do diff. Fecha a seção 9 para a 7a, com uma mudança de forma: no lugar de `ui.panels` e `panelLink`, reaproveita o nó `panel` da 8.4 (já no layout, recolhível, `visible: false` para só alimentar um menu) e um comando novo; a página separada com Voltar sai (o `panel` já é a superfície). A 7b (VSync) entra depois sobre o mesmo registro.

1. **Registro de ajustes** (`src/yuzu/theme/setting_registry.{h,cpp}`, sem `Settings::` dentro do tema: o registro recebe funções da janela). Cada entrada: ID público estável, tipo (`enum` com as opções e seus textos traduzidos, ou `range` com mínimo, máximo e passo), ler o valor efetivo, escrever, escopo (`global` ou `per-game`, pelo `UsingGlobal()` da opção) e um sinal de mudança. Entradas da 7a: `video.antialiasing` (enum, opções e textos de `ConfigurationShared::anti_aliasing_texts_map`) e `audio.volume` (range 0 a 200, passo 1, página 5).
2. **Uma operação por ajuste, partilhada:** `MainWindow::SetAntiAliasing(mode)` e `MainWindow::SetVolume(percent)` passam a ser o único caminho de escrita, chamado pelo botão de AA (clique e menu), pelo slider e pelo menu do volume, pelos atalhos de volume e pelo registro. Cada uma grava como o nativo grava hoje (`SetValue` no mesmo escopo; o volume desfaz o mudo, como o slider), atualiza o indicador nativo (`UpdateAAText`, `UpdateVolumeUI`) e emite a mudança que o registro repassa. Assim o indicador padrão e o do tema mostram o mesmo valor, venha a mudança de onde vier.
3. **Folha `setting`** (`key`, camada `ui`, em qualquer contêiner, inclusive `panel`): enum vira combo, range vira slider com o valor ao lado; o rótulo é o texto do emulador; `look` opcional como nas outras folhas. Escopo `per-game` aparece no rótulo ("(this game)"). A sincronização põe o valor no widget com os sinais bloqueados: abrir, trocar de tema, prévia e sincronizar **nunca** escrevem; só a ação do jogador escreve. `key` fora do registro é erro com caminho JSON.
4. **Comando `settings-menu:<panel>`** em `actions`: abre um menu com as folhas `setting` do `panel` nomeado, na ordem declarada (enum vira submenu com o valor marcado; range vira um slider num `QWidgetAction`). Painel ausente, que não seja `panel` ou sem nenhuma folha `setting` é erro com caminho JSON. Um mesmo painel alimenta a superfície e o menu.
5. **Rastro:** cada escrita vinda do tema dá uma linha de log (ID, valor, escopo, "theme").
6. **Dono do registro** (fecha `8.20-B1`): no programa há um só registro, o real, criado pela `MainWindow` e passado ao `ThemeHost` na construção; prévia e commit usam o mesmo, que a prévia só lê (escrever na prévia é ação do jogador, e grava). O registro simulado, que conta escritas, existe só no harness, injetado na construção do host do teste; nada troca o registro de um host vivo.
7. **Sem reentrada** (fecha `8.20-B2`): `UpdateVolumeUI` e `UpdateAAText` põem o valor nos controles nativos com `QSignalBlocker`, como a folha do tema; só o gesto do jogador chega a `SetVolume`/`SetAntiAliasing`. Teste: `SetVolume` emite a mudança uma vez e sincronizar com valor diferente não desfaz o mudo.

Fora, com o motivo: botão próprio na barra de status nativa (ela já tem AA e volume; o tema põe o botão do menu na sua própria faixa); `audio.mute` como ajuste (já existe o comando `mute-toggle`); VSync (7b, precisa dos modos de apresentação de `ConfigureGraphics`).

Testes: manifesto (`setting` com chave registrada e desconhecida; `settings-menu` com painel ausente, que não é `panel`, sem folha `setting`); harness Qt com registro simulado: folha e menu mostram o mesmo valor; mudar pela folha chama a escrita uma vez; mudança externa atualiza a folha sem escrever; trocar de tema e abrir a prévia não escrevem; escopo `per-game` aparece. Mutantes só no código tocado. `THEMES.md` publica a lista de ajustes registrados, tipo e escopo.

Aceite no Windows: um tema com AA e volume num `panel` e o mesmo painel num `settings-menu`; mudar AA pelo tema muda o botão nativo e vice-versa; volume pelo atalho move o slider do tema; num jogo com configuração própria, o rótulo diz "(this game)" e a escrita fica nele; reiniciar mantém os valores como o controle nativo mantém (o global sempre; o por jogo, se o nativo o mantiver, o que o aceite confere e anota).

**Parecer de desenho (revisor, 2026-12-01):** dois [B], `8.20-B1` (dono do registro simulado na prévia) e `8.20-B2` (reentrada do slider de volume), fechados pelos itens 6 e 7 (planejador, mesmo dia); a [D] da persistência por jogo entrou no aceite.

### 8.21 Relato: ajustes no tema, AA e volume (codador, 2026-12-01; `beffb40e..ae3c615c`)

```text
Item: 7a (desenho 8.20). Commits: `beffb40e..ae3c615c` (5 commits). Relato: `desenho-tecnico-ui-temas.md` 8.21.
Harnesses: theme-manifest-harness: 835 asserções, schema_check 622 casos, path_lint 60 arquivos; qt-library-harness: 17 casos / 3892 asserções (100%) e 17 / 3908 (150%).
Mutações: 14 de 14 derrubadas por asserção (4 no leitor, 10 no Qt: bloqueios da folha e do menu, ressincronia, escopo, faixa, registro no host, bloqueio e aviso do volume e do AA, desmudo do SetVolume); controle: sem mutação, os dois runs passam.
msvc-check: 13 arquivos, 4 checked, 9 not checked (Qt), 0 achados; qt-check `beffb40e`: 36 ok, 0 fail (clang++ com shadow e captura).
Não compilou na nuvem: nenhum (main_window.cpp só em -fsyntax-only pelo qt-check; MainWindow não liga no harness).
Só o Windows confirma: o aceite de 8.20 (linha em `windows-pending.md`), com o EmuAmp (botão AA/VOL sobre o painel oculto `quick`).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; o aviso de mudança corre só quando o indicador nativo é atualizado.
Lacunas locais decididas: IDs públicos em `setting_ids.h` sem Qt (o leitor não liga Qt); `SettingRegistry::NotifyChanged` chamado em `UpdateAAText`/`UpdateVolumeUI`, não só em Set*; `look` da folha só com `font`, `size`, `color`; rótulo do botão de menu "Quick settings" ou o `label` do item.
Parei por: fim da entrega.
```

- Teste da janela: `MainWindow` não liga no harness; `SetVolume`, `SetAntiAliasing`, `UpdateAAText` e `UpdateVolumeUI` são extraídos do texto de `main_window.cpp` para um fixture (`native_settings.inc`, como `theme_choice.inc`) e testados com `Settings::values` reais. A ligação do slider ao `SetVolume` no teste é a do harness, não a do código. (verificado)
- O aviso fica nas funções de sincronização: um diálogo de configuração ou a troca de jogo que chama `UpdateStatusButtons` também atualiza o tema sem escrever, e `SetVolume` emite uma vez. (verificado, harness)
- A roda do botão de volume passou a pedir o valor (`VolumeRequested`) e o `SetVolume` grava; antes desmutava por reentrada do slider, agora por `SetVolume`, o mesmo efeito. (verificado no código)
- Textos dos ajustes ficam no idioma da abertura (como o botão nativo de AA, que já não retraduzia). (hipótese de impacto pequeno)
- O `QSignalBlocker` no combo da folha é defensivo (`activated` só vem do jogador); a mutação dele não cai e não entrou na conta.



<!-- moved from docs/desenho-tecnico-ui-temas.md -->

### 4.1 Rascunho: buscador de metadados, ScreenScraper e TheGamesDB (planejador, 2026-11-19; substituído pelo desenho fechado 8.24)

Rascunho do planejador, sem revisão. **Retirada:** a versão "sem cliente embutido" (no registro) cai; o usuário quer o cliente pronto, e só o cadastro de desenvolvedor fica com quem precisar dele.

- **Forma:** opção desligada por padrão; ação explícita "Buscar metadados" (por jogo e para a coleção), nunca na varredura nem ao abrir a biblioteca. Grava na camada `scraper` de 4.2 (`library-metadata/<ID>/scraped/metadata.json` e `media/<ID>/scraped/`), separada do que o usuário escreveu, então a biblioteca continua offline e nada editado é sobrescrito. O log e um resumo dizem o que veio de qual serviço.
- **Mapeamento:** capa 2D → `cover`, captura → `screenshot`, logotipo (wheel) → `logo`, fanart → `fanart`, sinopse → `description`; também `developer`, `publisher`, `genre`, `releaseDate`, `players`, e `source` para o rastro. Imagem salva em PNG ou JPEG, reduzida a 4096 por eixo; vídeo fica para a 1.1.
- **Casamento:** pelo título do NACP e pelo ID do programa; sem hash do arquivo (XCI e NSP têm gigabytes). Resultado ambíguo pede escolha, não adivinha.
- **Credenciais, todas de quem usa; o Vibeden não tem conta nem registra aplicativo.** Campos em Ajustes: conta do ScreenScraper, chave do TheGamesDB e, se a API exigir (hipótese, a conferir), a credencial de desenvolvedor do ScreenScraper, que o build distribui **vazia**: quem quiser se cadastra como desenvolvedor e a preenche, ou a põe no seu fork. Guardadas no armazenamento de segredos do sistema, nunca em texto puro. Serviço sem o que precisa não aparece como ativo, e a ação diz qual campo falta e onde se obtém.
- **Limites:** respeitar cota e número de threads de cada serviço; cancelar e retomar; sem rede, a ação diz que não há rede e não toca em nada.
- **Porta aberta para fork e script:** a mesma camada `scraper` aceita arquivos gravados por fora. `METADATA.md` (entrega 5, junto de `THEMES.md`) publica o esquema do `metadata.json`, a regra do ID em 16 hexadecimais maiúsculos, os tetos de imagem e um exemplo; `vibeden --validate-metadata <pasta>` valida sem janela. Arquivo inválido é recusado por campo, com linha de log, e a cadeia segue.
- **A decidir antes do desenho fechado:** o que a API do ScreenScraper exige de fato; ordem entre os dois serviços por campo; se a primeira forma é uma ferramenta de linha de comando (que agentes também usam) antes da tela.

Aceite: respostas gravadas dos dois serviços no harness (sem rede) preenchem `scraped/`; campo editado à mão continua; sem credencial, a ação diz qual falta; `scraped/` escrito à mão também é lido; apagar `scraped/` cai na fonte seguinte, sem erro.

