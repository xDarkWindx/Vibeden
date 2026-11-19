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
