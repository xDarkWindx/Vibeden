# Vibeden desktop · contrato de implementação dos temas v1

Desenho para o codador e para revisão. Base inspecionada: `origin/dev` em `4341aa6c`. Companion do [plano de produto](plano-ui-temas.md). Os nomes de tipos e campos abaixo são propostas de implementação. Os símbolos citados como existentes foram conferidos na base.

**Integração com launchers.** O ES-DE inicia o Vibeden pela linha de comando existente, passando o caminho do jogo. O Vibeden carrega suas configurações salvas. Os vínculos de ações e ajustes descritos aqui são locais ao frontend Qt e servem aos temas e painéis em JSON.

## 1. Primeira demonstração que deve passar

Com uma janela principal aberta, editar um JSON para mover as ações da barra superior para uma coluna esquerda, trocar três botões por um menu e mover a busca da biblioteca para baixo da grade. Confirmar que o mesmo atalho, o clique e o controle ainda acionam o mesmo comando uma única vez. Em seguida trocar a grade por um carrossel e abrir o mesmo jogo. O contador de início de varreduras deve continuar igual durante essas mudanças. Esse caso testa **posição e tipo de componente tanto na interface quanto na biblioteca**.

## 2. Limites de propriedade no Qt

| Dono | Responsabilidade e ponto de integração |
|---|---|
| `MainWindow` em `src/yuzu/main_window.cpp` | Continua dono da superfície de jogo, sessões, diálogos, menus nativos, serviços e ações existentes. Acrescentar um host QWidget para a composição da tela de biblioteca. No modo janela única, alternar esse host inteiro com a superfície de jogo. Em janela separada, preservar o fluxo atual de abrir, focar e fechar o jogo. |
| Código novo em `src/yuzu/theme/` | Catálogo de pacotes, leitura de JSON, validação e resolução para árvores tipadas imutáveis; construtor Qt de widgets. Registrar fontes no CMake do frontend e os pacotes embutidos em QRC. Usar o mesmo leitor para arquivos QRC e para pacotes editáveis. |
| `GameList` em `src/yuzu/game/game_list.cpp` | Dono de modelo, sessão de navegação e comandos de jogos. O host da interface recebe a biblioteca como um filho único. A biblioteca compõe seus próprios filhos. Manter as conexões públicas de `MainWindow` com `GameList`. |
| `GameListModel`, `GameListWorker` em `src/qt_common/game_list/` | Catálogo e varredura existentes. O worker continua responsável por ler o pacote. A fábrica de widgets recebe índices do modelo e dados já obtidos. |
| `ConfigureUi`, `UISettings`, `QtConfig` | Seleção de pacotes, migração e persistência em `src/yuzu/configuration/` e `src/qt_common/config/`. `UpdateUITheme()` aplica paleta, fontes, ícones e estilos também nos diálogos existentes. |
| Overlay e configurações | Na v1, a árvore de composição cobre a janela principal de navegação e a biblioteca. Os formulários de configuração, diálogos de arquivo e overlay usam os estilos da interface. O overlay conserva métricas, ordem de coleta e ciclo de atualização. A reorganização interna desses formulários fica fora desta primeira gramática. |

## 3. Modelo de configuração

Um pacote local é uma pasta com `theme.json` e recursos relativos. O manifesto requer `formatVersion: 1`, `id`, `name` e pelo menos uma seção entre `ui` e `library`. IDs estáveis em ASCII minúsculo, números e hífen. `ui.layout` compõe a janela. Uma folha `libraryHost` encaixa a composição de `library.layout` do pacote selecionado para a biblioteca. Cada seção omitida fica fora do seletor correspondente. Se uma seção declarar apenas estilos, herda o layout base dessa camada.

**Nós e vínculos.** Todo nó tem `type` e pode ter `id`, único dentro de sua camada. `row`, `column` e `stack` têm `children` ordenados. Linhas e colunas aceitam `gap`, `padding` e filhos com peso `grow`; números em pixels lógicos para distâncias, peso inteiro ≥ 0. `stack` ocupa um mesmo retângulo e desenha em ordem de declaração. Folha decorativa é transparente à entrada. Reposicionar significa reordenar os filhos ou mover o nó entre contêineres. Não persistir ponteiros de widgets no estado da aplicação.

| Tipo da folha | Local válido | Contrato |
|---|---|---|
| `actions` | UI ou biblioteca | `items` é uma lista ordenada de IDs de comandos. `presentation` aceita `buttons`, `menu` ou `iconButtons`. O menu usa botão com nome acessível e itens traduzidos; botão só de ícone preserva tooltip e nome. |
| `libraryHost` | UI | Exatamente um por layout resolvido. Encaixa o mesmo objeto GameList ao mover ou substituir o conteúdo ao redor dele. |
| `collection` | Biblioteca | Exatamente uma por layout resolvido. `view` aceita `tree`, `list`, `grid` e `carousel`. Lista textual é uma vista plana. Árvore conserva diretórios e colunas. Grade e carrossel usam a mesma projeção plana. |
| `search` | Biblioteca | Campo de busca ligado ao texto da sessão. Se omitido, o comando de busca abre o campo transitório com o mesmo texto. |
| `details`, `text`, `image` | Biblioteca | Detalhes agrupam metadados disponíveis. Texto usa `field` permitido, como `title` ou `playTime`. Imagem usa `sources` ordenadas e `fit` igual a `contain` ou `cover`. Recolher campos opcionais ausentes com o espaçamento correspondente. |
| `hints` | UI ou biblioteca | Mostra ações disponíveis para o foco atual e o mapeamento de entrada ativo. Textos, ícones de controle e habilitação vêm do frontend. |

Exemplo de pacote que move comandos para a lateral e busca para o rodapé. Os IDs de comando são públicos do formato e independentes dos nomes gerados pelo Qt Designer.

```json
{
  "formatVersion": 1,
  "id": "lateral",
  "name": "Biblioteca lateral",
  "ui": {
    "layout": {
      "type": "row",
      "children": [
        {
          "type": "column",
          "children": [
            { "id": "atalhos", "type": "actions", "presentation": "menu",
              "items": ["open-file", "add-directory", "settings"] }
          ]
        },
        { "id": "conteudo", "type": "libraryHost", "grow": 1 }
      ]
    }
  },
  "library": {
    "layout": {
      "type": "column",
      "children": [
        { "id": "jogos", "type": "collection", "view": "grid", "grow": 1 },
        { "id": "busca", "type": "search" }
      ]
    }
  }
}
```

Para transformar essa UI em barra superior, o contêiner externo passa de `row` para `column` e `atalhos.presentation` passa de `menu` para `buttons`. Para obter lista com detalhes à direita, envolver `jogos` e uma folha `details` em uma `row` e usar `view: list`. Todos os exemplos anteriores com IDs omitidos continuam válidos. Cada componente de cada seção usa um tipo documentado, sem nomes de classes Qt ou execução de código no JSON.

**Propriedades adicionais da v1.** `ui.style` e `library.style` aceitam `surface`, `text`, `accent`, `focus` (cores #RRGGBB), `font` (família instalada ou arquivo local), `density` (compact/normal/large) e mapa `icons` por nome semântico. A biblioteca pode declarar `variants` como mapa de ID para lista de ajustes `{target,set}` e `breakpoints` como lista de `{maxWidth,patches}`. `target` identifica nó nomeado na camada. `set` admite as propriedades do tipo e `order` para permutar os IDs dos filhos diretos de um contêiner. Validar que a permutação cita todos os filhos uma vez. Para estruturas alternativas completas, a variante pode fornecer `layout` no lugar dos ajustes. A UI aceita o mesmo mecanismo. Resolver base → variante → menor maxWidth aplicável em pixels lógicos disponíveis ao host → preferências de acessibilidade. Revalidar tipos e cardinalidade em todas as combinações declaradas. Clássico, Estúdio e Sala são dados desse formato; publicar esquema JSON e o guia com os mesmos exemplos exercitados pelo leitor.

## 4. Contratos C++ e aplicação no Qt

Interfaces indicativas; escolher convenções de erro e nomes finais do projeto.

```cpp
struct ThemeChoice { QString uiId, uiVariant, libraryId, libraryVariant; };
struct GameKey { quint64 programId; QString fullPath; };
struct LibraryCursor {
    std::optional<GameKey> selected;
    QString filter, focusedNode;
    int visibleOrdinal, scrollOffset;
};
struct ThemeProblem { QString package, jsonPath, message; };
// ParsePackage(bytes, root) -> ThemePackage | ThemeProblem
// Resolve(choice, uiWidth, libraryWidth, preferences) -> ResolvedTheme | ThemeProblem
// BuildHost(resolvedLayer, bindings) -> staged QWidget tree | ThemeProblem
```

Representar os tipos do JSON por enums/structs após ParsePackage; traduzir `buttons` ou `menu` em widgets apenas em BuildHost. `QHBoxLayout` e `QVBoxLayout` para os eixos e `QStackedLayout::StackAll` com ordem explícita para camadas. Um registro fechado associa ID de comando a uma QAction da janela ou a uma QAction persistente de GameList. Ligar ações de biblioteca às operações existentes uma vez, com índice fonte resolvido no instante da execução. Botões usam `QToolButton::setDefaultAction`; menus usam `addAction` com a mesma instância. A janela permanece dona dos atalhos. Manter um caminho nativo para Aparência inclusive em temas que omitem o comando. Diálogos modais, editor de busca e menus recebem foco antes da navegação da coleção. Adaptar a conexão de ControllerNavigation que hoje sempre posta na vista corrente para encaminhar ao controle focado e respeitar janela modal, captura do jogo e configuração de botões.

**Troca atômica na thread da UI.** Ler e validar em área temporária; capturar cursor e construir novos contêineres ocultos com um espaço reservado ao GameList. Se a construção concluir, bloquear notificações recursivas de seleção durante o encaixe, retirar GameList do pai antigo, inseri-lo no novo e só então liberar a árvore antiga com deleteLater. Se apenas a paleta mudar, aplicar o estilo sem reconstruir a coleção. Reconectar sinais da vista com a vida do novo receptor. Restaurar busca, entrada, posição visível e foco pelo ID; se o nó sumiu, focar a coleção. Em erro, conservar janela anterior e mostrar a propriedade inválida. Prévia roda o mesmo fluxo em memória com cópia do cursor e escolha anterior; Cancelar restaura ambas. Aplicar persiste as duas camadas juntas.

## 5. Árvore, projeção plana e ações

Hoje `GameList::ResetViewMode()` chama `SetFlat` e `PopulateAsync` ao cruzar a fronteira árvore/plano. `GameListModel::AddEntry` muda o pai conforme `m_flat`; `DonePopulating` acrescenta Favoritos e Adicionar pasta no modo árvore. Fechar essa dependência antes dos temas.

1. Manter a árvore como fonte canônica. Adicionar uma projeção plana somente de leitura (`QAbstractProxyModel`) na thread da UI. Guardar uma lista ordenada de `QPersistentModelIndex` da coluna de nome de jogos reais. Descer pelos diretórios, pular o ramo de cópias de Favoritos e as entradas de comando. Uma cópia em Favoritos continua válida como seleção na árvore. Para listar favoritos na projeção, filtrar os jogos reais pela lista de IDs favorita.
2. Implementar `index`, `parent`, `rowCount`, `columnCount`, `mapToSource`, `mapFromSource` e encaminhar roles. Preservar coluna no mapeamento. Invalidar projeção ao iniciar reset/população; refazer uma vez ao concluir. Fora de população, tratar inclusão, remoção, reordenação e edição de dados; antes da invalidação capturar o cursor e restaurar após a atualização. Um índice persistente não sobrevive a reset.
3. Generalizar SetModel das vistas planas para receber modelo de apresentação. Mover filtro e contagem para a projeção plana; conservar o filtro hierárquico da árvore. Ajustar o resultado único de Enter na busca, hoje obtido da árvore. Converter índice visual para fonte antes de ValidateEntry, menu de contexto, propriedades e favoritos. Preservar diretórios, entradas especiais, múltiplos programas por arquivo e ações contextuais existentes. Remover o acoplamento SetFlat/PopulateAsync da troca de vista. Preservar varredura em mudança real de diretório ou idioma.
4. Formar GameKey com ProgramIdRole e FullPathRole tal como emitidos, inclusive ID zero. Usar também o ramo da árvore e a ordem visível no cursor para distinguir favoritos ou ocorrências da mesma entrada. Ao desaparecer uma entrada, escolher a vizinha visível pelo ordinal limitado ao total. Gravar o cursor antes de ValidateEntry limpar o filtro ao iniciar o jogo; restaurar depois do retorno, respeitando qualquer repopulação em andamento.
5. Obter título por TitleRole ou nome do arquivo e tempo pela coluna de play time. A apresentação solicita mídia ao provedor da seção 10. O worker mantém a origem do ícone do NUP em resolução original. DecorationRole pode atender consumidores Qt legados por meio do provedor. A vista textual consome apenas os campos de texto.

**Caso obrigatório da entrega 1 — dois programas no mesmo arquivo.** Na base `e879decb`, ValidateEntry envia caminho e ProgramIdRole a OnGameListLoadFile, que preenche params.program_id. Em AddGamePopup, as duas ações capturam apenas path. BootGameFromList recebe o caminho e StartGameType e cria parâmetros padrão. BootGame entrega esses parâmetros ao loader e a LoadROM. O ID se perde antes da escolha do programa, mesmo quando a projeção selecionou a linha correta.

No menu contextual, capturar por valor o caminho e o program_id da entrada sob o clique. Ampliar o sinal BootGame de GameList e o slot BootGameFromList para transportar ambos e StartGameType. Fazer ativação direta e menu convergirem no ponto que atribui params.program_id e chama BootGame. Preservar os modos Normal e Global e a semântica existente para ID zero. O modo escolhe a origem da configuração; o programa é sempre o da entrada alvo.

Teste dirigido: duas entradas A e B compartilham caminho, com IDs diferentes e B fora da posição padrão. Acionar B por ativação direta, menu Normal e menu Global. Incluir o caso de A previamente selecionada e menu aberto sobre B após filtrar a grade. Verificar na fronteira de boot o mesmo caminho e ID de B nas três chamadas, com modos Normal, Normal e Global. Com arquivo multiprograma disponível, confirmar o título efetivamente carregado e a escolha do perfil. O teste de mapeamento do índice por si só não cobre o transporte do ID.

## 6. Carrossel Sala e ciclo de execução

A vista existente usa QListView com itens uniformes. Para profundidade, acrescentar uma vista de coleção com geometria comum a pintura, navegação, acessibilidade e hit-test. Configuração de exemplo para a folha `collection`:

```json
{"type":"collection","view":"carousel","focusAnchor":0.22,"neighborScale":0.85,"overlap":0.40,"visibleNeighbors":5}
```

`focusAnchor` é a fração horizontal da largura útil onde fica o centro selecionado (0–1); `neighborScale` em (0,1], `overlap` em [0,1), `visibleNeighbors` de 0 a 12 por lado. Para distância d, multiplicar a dimensão base por scale^abs(d). Separar centros vizinhos por metade da soma das larguras menos overlap vezes a menor largura. Alinhar verticalmente pelo centro da faixa. Percorrer só vizinhos existentes, recortar pelo viewport, desenhar do mais distante ao foco; em empates pintar primeiro o de índice menor. Testar o clique na ordem inversa. Esquerda/direita avançam uma entrada visível; Home/End vão às pontas. Expor os mesmos retângulos em indexAt/visualRect e revelar seleção ao navegar. Tamanho do cartão e arte são independentes; ícone NUP usa contain. Movimento reduzido fixa imediatamente a posição final. Com fundo e título fixos, seleção atualiza apenas as regiões ligadas ao jogo.

Parar animações, timers visuais e fila de mídia ao entrar em BootGame, antes do trecho custoso de carga; em falha ou cancelamento restaurar a apresentação que estava visível. OnEmulationStopped restaura uma vez, mesmo com chamadas repetidas. Distinguir biblioteca oculta, jogo em janela separada com biblioteca visível e execução parada. Na janela separada manter a coleção visível estática e suas ações aplicáveis, suspendendo animações e prefetch durante o jogo. Uma tarefa de mídia recebe chave do recurso, geração da composição e chave de entrada; decodifica para QImage e entrega pela fila Qt. Criar QPixmap e publicar no receptor vivo apenas se as chaves ainda coincidirem. Limitar pedidos a itens visíveis e vizinhos configurados; descartar trabalho obsoleto ao trocar seleção ou tema.

## 7. Migração, distribuição e recuperação

Em QtConfig, guardar uma única preferência versionada de aparência com os quatro campos de ThemeChoice; atualização íntegra no fluxo existente de salvar configurações. Chave ausente em perfil anterior seleciona classic/classic e mapeia game_list_mode para a variante tree/grid/carousel. Conservar o tema Qt anterior como base de cor de Clássico e preservar estado do cabeçalho e diretórios. Instalação nova usa o padrão de produto aprovado; até a medição, usar Clássico. Nunca marcar `is_game_list_reload_pending` por mudança exclusivamente visual. Restaurar pacote ausente somente na camada afetada, informar origem e motivo no diagnóstico e oferecer seleção em Aparência.

Registrar os pacotes `classic`, `studio` e `lounge` em recursos da aplicação. Descobrir também filhos diretos de themes/ sob o diretório de dados escolhido pelo frontend, inclusive modo portátil. ID embutido é reservado. Colisão entre pacotes externos gera diagnóstico nos dois. Criar cópia editável gera pasta e ID livres, copia recursos e só publica após escrita completa. Recarregar por ação explícita; validar versão, caminho canônico contido na pasta inclusive links, cores, tipos, enumerações, recursos e limites antes de aplicar. Limites iniciais de implementação: manifesto até 1 MiB, árvore até 256 nós e 16 níveis, imagens até 4096 por eixo. Erro estrutural aponta arquivo e caminho JSON; imagem opcional ausente segue a cadeia de mídia. Previews não sobrescrevem preferências salvas. Distribuir junto o schema, a lista de comandos e campos e um pacote editável de exemplo derivado de um oficial.

**Autoria por agentes (entrega 5; usuário, 2026-11-19).** Quem escreve tema quase sempre é uma LLM; à mão continua possível. Por isso a distribuição leva, ao lado do schema: (1) `THEMES.md`, guia curto em inglês feito para ser colado num agente, com o vocabulário fechado (tipos, comandos, campos, `sources`, faixas), as regras de recursos e três exemplos completos que o harness valida; (2) `description` e `examples` em cada campo do schema; (3) `vibeden --validate-theme <pasta>`, sem abrir janela, com saída de uma linha por problema (`arquivo`, caminho JSON, mensagem) e código de saída, para o agente corrigir em laço; (4) mensagens de erro que dizem o valor aceito, não só o recusado. Aceite: um agente sem acesso ao código, só com `THEMES.md` e o validador, cria a demonstração da seção 1 e um tema com vídeo (quando houver) até zerar o validador.

## 8. Entregas e portões para o codador

| Ordem | Diff verificável | Evidência para revisão |
|---|---|---|
| 1 | Árvore canônica, projeção, cursor e ações por índice fonte | Alternar árvore → grade → árvore durante e depois da varredura; contador de PopulateAsync sem incremento pela troca. Testar favoritos, duas cópias do mesmo título, coleção vazia, arquivo removido, busca com resultado único e menu sobre o jogo correto. |
| 2 | Leitor tipado, resolvedor e esquema | Fixtures dos três pacotes e do exemplo lateral; IDs repetidos, host duplicado, enum inválido, profundidade acima do limite, ordem incompleta e versão futura. Comparar cada rejeição real ao caminho JSON esperado. |
| 3 | Host Qt e ações móveis; Clássico | Executar a demonstração da seção 1; conferir menus, atalhos, campos editáveis, escala de 150%, tradução e gamepad. Cancelar prévia após mover o host. Conferir ausência de widgets órfãos, conexões repetidas e perda de foco. |
| 3.22 | Reforço do harness Qt | Encerrado por decisão do usuário (3.31). |
| 3d | Teclado na tela e retorno ao frontend | bloqueado (parecer 3d.15). |
| 4 | Grade/lista Estúdio, carrossel Sala, variantes e tamanhos | Com a rede desligada apresentar a mesma coleção como grade com detalhes, lista com detalhes e carrossel. Testar só título/ícone, imagem ausente, clique na sobreposição e troca de tema durante uma entrega de imagem atrasada. |
| 4a | Manifesto, política de carga e provedor de mídia | aprovado (parecer 4a.11). |
| 4b | Widgets visuais, Estúdio, Sala e Vitrine | aprovado (parecer 4b.9) |
| 5a | Aparência e cores do Clássico sem legado | aprovado (parecer 6.2; `5a-B1` fechado em 6.3) |
| 5b | Diálogo de Aparência | aprovado (parecer 6.2) |
| 5c | Autoria por agentes | aprovado (`validation-log.md`, 2026-11-30) |
| 5 | Aparência, migração e pacotes distribuídos | Rodar as nove combinações. Atualizar perfil antigo; reiniciar; remover pacote personalizado; restaurar somente a camada afetada. Criar e editar um pacote fora da árvore de fontes. |
| 5d | Menu Themes e editor de metadados | entregue (validation-log.md) |
| 6b | Jogo dentro da composição | aprovado (revisão de 2026-11-30; `6b-B1` fechado); falta o Windows. |
| 6 | Suspensão e desempenho (desenho fechado `6`) | aprovado (parecer 6.2; `6-B1` fechado em 6.3); falta o A/B no Windows |
| 8 | Overlay personalizável | aprovado (revisão de 2026-11-30, `validation-log.md`); falta o Windows. |
| 8.4 | Peças do EmuAmp (comandos, `panel`, `status`, métricas, LED de shaders) | aprovado (revisão de 2026-11-30, em 8.5); falta o Windows. |
| 8.1c | Prova principal "EmuAmp" (desenho fechado `8.6`) | aprovado, com os ajustes `8.9` (revisão de 2026-12-01); falta o Windows e a tela cheia deslocada (aberta). |
| 8.12 | Temas fora do executável (desenho fechado `8.12`) | aprovado (`8.12-B1` fechado em `0b6dac63`); falta o Windows. |
| 8.14 | Ajuste do Lounge (relato `8.14`) | aprovado (revisão de 2026-12-01, sem [B]); falta o Windows. |
| 8.1 | Prova "launcher" (desenho fechado `8.8`) | aprovado (revisão de 2026-12-01, sem [B]); falta o Windows. |
| 4.2 | Prioridade das fontes de metadados (desenho fechado `8.16`) | aprovado (revisão de 2026-12-01); falta o Windows |
| 8.1b | Prova "lista com detalhes" (desenho fechado `8.18`) | aprovado (revisão de 2026-12-01); falta o Windows |
| 7a | AA e volume no tema (desenho fechado `8.20`) | aprovado (revisão de 2026-12-01); falta o Windows. |
| 7 | Painéis personalizados da seção 9 | 7b: VSync com capacidades reais do dispositivo e escopo global/por jogo. Validar sincronização com os controles padrão. |

O primeiro diff pode ser revisado e revertido isoladamente. Só avançar da projeção para o host quando os comandos existentes atuarem no jogo correto em todas as vistas. A validação do documento é de desenho; os números de desempenho e os testes de runtime pertencem à implementação.

O [registro](history/desenho-tecnico-ui-temas-record.md) reúne as entregas 1 (aprovada em `e3ef794`), 2 (aprovada em 2.6), 3a (aprovada em 3.2) e 3.22 (encerrada em 3.31).

### Metadados locais da biblioteca

Para uma cópia extraída, crie `vibeden-game.json` ao lado do arquivo `main` efetivamente listado. Isso funciona também quando o ID do programa está ausente e a pasta imediata se chama `exefs`. Para compartilhar os ajustes entre cópias com o mesmo ID, use `library-metadata/<ID em 16 hexadecimais maiúsculos>/metadata.json` dentro do diretório de configuração do Vibeden. Ambos os caminhos usam o mesmo formato:

```json
{
  "title": "Pokémon Pokopia",
  "icon": "pokopia.png"
}
```

Os campos são independentes e opcionais: `title`, `description`, `icon`, `developer`, `publisher`, `genre`, `releaseDate` (`AAAA`, `AAAA-MM` ou `AAAA-MM-DD`), `players` (texto de até 32 caracteres) e `rating` (número de 0 a 1). Campo de tipo ou forma errados é recusado sozinho; chave desconhecida não recusa o arquivo; os dois dão uma linha de log por arquivo. A imagem fica ao lado do JSON, em PNG ou JPEG. O arquivo específico da cópia tem precedência por campo sobre o arquivo por ID. A camada do buscador, `library-metadata/<ID>/scraped/metadata.json` e `media/<ID>/scraped/`, tem o mesmo formato; a ordem entre as fontes (8.16) se escolhe em Configurar → UI e fica em `metadata_text_order` e `metadata_image_order` (`none` desliga todas). Sem mudar a ordem, vêm depois os metadados do loader. Para jogos abertos pelo `main` sem título, mostrar o ID real do programa quando disponível. Se o ID for zero, usar o nome da pasta. Para o ícone, usar o padrão quando nenhuma imagem estiver disponível. Atualize a lista de jogos após editar o arquivo. Os campos só afetam a apresentação do catálogo. O boot e a configuração por jogo continuam usando o caminho e o ID da entrada.

Teste dirigido para o Windows: com a varredura atualizada, abrir a entrada que aponta para `updates/655360/exefs/main`. Com o exemplo acima, conferir título pesquisável e ícone sob árvore, grade e carrossel, e confirmar o mesmo programa no boot. Repetir com ícone inválido, título omitido e JSON removido. Para um `main` sem título, conferir o ID pesquisável e, numa entrada sem ID, o nome da pasta.

O editor de metadados de NUP fica para uma etapa futura.

### Entrega 4.0 Prova "vitrine" (planejador, 2026-11-19; referência do usuário: Art Book Next no ES-DE)

Tela alvo: logo e sinopse à esquerda, captura à direita esvaecendo no fundo, faixa de capas embaixo e barra de dicas do controle. A gramática da v1 cobre a composição (`column`, `row`, `grow`, `collection` `carousel` com `neighborScale: 1` e `overlap: 0`, `hints`). Faltam quatro peças, que entram na entrega 4 (decidido; não é cópia do tema do ES-DE, só a mesma ideia de layout):

1. Fonte `logo` na cadeia de mídia: `media/<ID>/logo.png|jpg`, depois de `cover` e `screenshot` na ordem da seção 10.
2. Texto `field: "description"`, lido dos metadados locais (`description` em `vibeden-game.json` e `metadata.json`, mesma precedência por campo); o NACP não traz sinopse. Ausente: o nó recolhe.
3. `align` em `image` (`start`, `center`, `end`, por eixo) para `contain`; o logo encosta à esquerda.
4. `effects` em imagem estática, só `fade` (bordas em gradiente), `fog` e `dim`, aplicados uma vez na decodificação e guardados junto da imagem pronta; nada por quadro. `tint`, `desaturate`, `blur` e vídeo ficam para a 1.1.

**O que o Art Book Next mostra além da tela** (lido em `anthonycaccese/art-book-next-es`, README, 2026-11-19; licença CC BY-NC-SA, então nada dele entra no pacote: só a ideia). As opções do tema são **eixos independentes** escolhidos pelo jogador: proporção (`16:9`, `16:10`, `4:3`, `3:2`, `1:1`, automática), arte do jogo (`Image`, `Image (Cropped)`, `Boxart`, `Logo`), metadados ligados ou não, tamanho de fonte e esquema de cor (`Default`, `Light`, `OLED` e outros). A variante única da v1 obrigaria o autor a declarar o produto das combinações. Decidido para a entrega 4:

5. `options`: mapa de grupo → escolhas, cada escolha com a mesma lista `{target,set}` das variantes e, para cor, um `style` parcial. O jogador escolhe uma por grupo; ordem de resolução: base → variante → grupos na ordem declarada → breakpoint → acessibilidade. O leitor valida cada escolha isolada e a combinação dos padrões; um conflito entre grupos (dois grupos mexendo na mesma propriedade do mesmo nó) é erro com os dois caminhos JSON. `ThemeChoice` passa a guardar o mapa grupo → escolha (persistência na entrega 5).
6. Breakpoint por proporção: `minAspect` e `maxAspect` opcionais ao lado de `maxWidth`, para o caso 4:3 contra 16:9 sem depender só da largura.

Fora: rótulo do sistema ("Nintendo Switch"), sem dado útil num emulador de uma plataforma. A mídia vem de `media/<ID>/`, preenchida à mão, ou de `media/<ID>/scraped/`, preenchida pelo buscador de 4.1, por fork ou por script.

Aceite: fixture `vitrine` no `theme-manifest-harness`; na tela, Pokopia só com ícone (logo ausente, sinopse ausente) continua com título legível e a faixa navegável pelo controle.

```json
{"formatVersion": 1, "id": "vitrine", "name": "Vitrine",
 "library": {"layout": {"type": "column", "children": [
   {"type": "row", "grow": 3, "children": [
     {"type": "column", "grow": 1, "padding": 24, "children": [
       {"type": "image", "sources": ["logo"], "fit": "contain", "align": "start"},
       {"type": "text", "field": "title"},
       {"type": "text", "field": "description"}]},
     {"type": "image", "grow": 1, "sources": ["screenshot", "cover"], "fit": "cover",
      "effects": [{"type": "fade", "sides": ["left", "bottom"], "width": 160}]}]},
   {"type": "collection", "id": "faixa", "view": "carousel", "grow": 2,
    "focusAnchor": 0.5, "neighborScale": 1, "overlap": 0, "visibleNeighbors": 4},
   {"type": "hints"}]}}}
```

Arquivadas em 2026-11-30 (planejador): as provas 4.0b, 4.0c e 4.0d (peças entregues na 4b; o formato vigente está no esquema e em `dist/themes/THEMES.md`) e o desenho fechado 5b, 5c e 6 (entregue e aprovado) estão no [registro](history/desenho-tecnico-ui-temas-record.md).

### Entrega 4.0e Carregar o que der, e o padrão seguro no resto (usuário, 2026-11-19)

Política de carga dos pacotes, valendo a partir da entrega 4 (até lá, o leitor recusa como hoje):

- **Valor com leitura segura é corrigido, não recusado:** número fora da faixa vai ao limite mais próximo (`neighborScale`, `overlap`, `visibleNeighbors`, `tilt`, tamanhos, raios, alfas); `minSize` acima de `maxSize` vale o máximo. Cada correção dá uma linha de log com arquivo, caminho JSON, valor lido e valor usado, e um contador por pacote que Aparência mostra.
- **Sem leitura segura, recusa:** tipo errado, enumeração desconhecida, ID repetido, cardinalidade (`libraryHost`, `collection`), `order` incompleto, versão futura, recurso fora da pasta, imagem ou fonte inválida. Aí vale a cadeia de padrão seguro: na troca, a composição anterior fica; na abertura, a camada afetada cai no Clássico embutido; se o próprio Clássico falhar, a janela de antes do tema (a `GameList` direto na janela), com erro no log. Recurso opcional ausente segue a cadeia de mídia, sem recusar o pacote.
- **Teste:** os casos de recusa do `theme-manifest-harness` que viram correção (`neighborScale` 0, `overlap` 1) passam a conferir o valor usado e a linha de log; os outros continuam recusados.

### Entrega 4.1 Buscador de metadados: ScreenScraper e TheGamesDB (em desenho; usuário, 2026-11-19)

Rascunho do planejador, sem revisão. **Retirada:** a versão "sem cliente embutido" (no registro) cai; o usuário quer o cliente pronto, e só o cadastro de desenvolvedor fica com quem precisar dele.

- **Forma:** opção desligada por padrão; ação explícita "Buscar metadados" (por jogo e para a coleção), nunca na varredura nem ao abrir a biblioteca. Grava na camada `scraper` de 4.2 (`library-metadata/<ID>/scraped/metadata.json` e `media/<ID>/scraped/`), separada do que o usuário escreveu, então a biblioteca continua offline e nada editado é sobrescrito. O log e um resumo dizem o que veio de qual serviço.
- **Mapeamento:** capa 2D → `cover`, captura → `screenshot`, logotipo (wheel) → `logo`, fanart → `fanart`, sinopse → `description`; também `developer`, `publisher`, `genre`, `releaseDate`, `players`, e `source` para o rastro. Imagem salva em PNG ou JPEG, reduzida a 4096 por eixo; vídeo fica para a 1.1.
- **Casamento:** pelo título do NACP e pelo ID do programa; sem hash do arquivo (XCI e NSP têm gigabytes). Resultado ambíguo pede escolha, não adivinha.
- **Credenciais, todas de quem usa; o Vibeden não tem conta nem registra aplicativo.** Campos em Ajustes: conta do ScreenScraper, chave do TheGamesDB e, se a API exigir (hipótese, a conferir), a credencial de desenvolvedor do ScreenScraper, que o build distribui **vazia**: quem quiser se cadastra como desenvolvedor e a preenche, ou a põe no seu fork. Guardadas no armazenamento de segredos do sistema, nunca em texto puro. Serviço sem o que precisa não aparece como ativo, e a ação diz qual campo falta e onde se obtém.
- **Limites:** respeitar cota e número de threads de cada serviço; cancelar e retomar; sem rede, a ação diz que não há rede e não toca em nada.
- **Porta aberta para fork e script:** a mesma camada `scraper` aceita arquivos gravados por fora. `METADATA.md` (entrega 5, junto de `THEMES.md`) publica o esquema do `metadata.json`, a regra do ID em 16 hexadecimais maiúsculos, os tetos de imagem e um exemplo; `vibeden --validate-metadata <pasta>` valida sem janela. Arquivo inválido é recusado por campo, com linha de log, e a cadeia segue.
- **A decidir antes do desenho fechado:** o que a API do ScreenScraper exige de fato; ordem entre os dois serviços por campo; se a primeira forma é uma ferramenta de linha de comando (que agentes também usam) antes da tela.

Aceite: respostas gravadas dos dois serviços no harness (sem rede) preenchem `scraped/`; campo editado à mão continua; sem credencial, a ação diz qual falta; `scraped/` escrito à mão também é lido; apagar `scraped/` cai na fonte seguinte, sem erro.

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

Os rascunhos 4.2 e 8.1b, o de vídeo e efeitos da v1.1 e, aprovados em 2026-12-01, o desenho 8.8, os relatos 8.14 e 8.15 e os pares 8.16/8.17 (4.2) e 8.18/8.19 (8.1b) estão no [registro](history/desenho-tecnico-ui-temas-record.md).

## 9. Telas personalizadas e menus de ajustes na barra de status

**Forma vigente:** desenho 8.20 (seção 8), que troca `ui.panels`, `panelLink` e a página com Voltar pelo `panel` da 8.4 e pelo comando `settings-menu:<panel>`; o exemplo abaixo é o desenho original, mantido pelo vínculo e pelo aceite.

Os menus e formulários padrão conservam seus controles, posições, ordem e interações. Recebem paleta, fontes e ícones do tema. A liberdade de composição inclui superfícies adicionais que o autor declara em `ui.panels`. Cada painel tem ID, título e uma árvore própria com row, column, ações e folhas `setting`. O painel pertence ao pacote da interface e pode ser aberto mesmo durante um jogo, conforme a disponibilidade de cada ajuste.

Exemplo de pacote completo. Um único painel alimenta uma tela aberta pela barra superior e um menu aberto pelo botão na barra de status.

```json
{
  "formatVersion": 1,
  "id": "meus-ajustes",
  "name": "Meus ajustes",
  "ui": {
    "panels": {
      "rapidos": {
        "title": "Ajustes rápidos",
        "layout": {
          "type": "column",
          "children": [
            {"type": "setting", "key": "video.vsync"},
            {"type": "setting", "key": "video.antialiasing"},
            {"type": "setting", "key": "audio.volume"}
          ]
        }
      }
    },
    "layout": {
      "type": "column",
      "children": [
        {"type": "panelLink", "panel": "rapidos", "openAs": "page"},
        {"type": "libraryHost", "grow": 1}
      ]
    },
    "statusBar": [
      {"type": "panelLink", "panel": "rapidos", "openAs": "menu"}
    ]
  }
}
```

**Construção.** Resolver panelLink no carregamento. A página abre como superfície acessória da MainWindow, com título e Voltar; ao fechar, devolver o foco ao acionador. Para o menu usar um QToolButton permanente na região de extensões da QStatusBar. O menu percorre as folhas do painel na ordem declarada; enum vira submenu com valor marcado, booleano vira item marcável, faixa numérica vira editor limitado via QWidgetAction. A página renderiza as mesmas opções como combo, caixa de seleção e slider com valor. Registrar componentes extras junto ao host da janela para permitir a sua remoção ao trocar tema. A barra segue a preferência de visibilidade do usuário. IDs e textos do pacote identificam o painel; os rótulos e valores das configurações vêm do emulador.

**Vínculo.** Criar no frontend um registro de ajustes com IDs públicos estáveis, leitura de estado efetivo, opções válidas, escopo de escrita, disponibilidade, operação de aplicação e notificação de mudança. VSync e AA são enumerações, volume é faixa. Extrair de ConfigureGraphics a resolução dos modos de apresentação suportados e as regras de herança do VSync; extrair das ações de AA e volume de MainWindow os caminhos de alteração e atualização visual. Os controles padrão e personalizados passam a partilhar as mesmas operações. Mostrar no painel o escopo do ajuste (global ou por jogo) que o binding pode editar explicitamente. Se não houver contexto de escrita inequívoco, desabilitar com o motivo. A seleção revalida o estado do backend e do jogo, grava no mesmo escopo e respeita o mesmo momento de aplicação da opção nativa. Um campo do JSON nunca dispara escrita por abertura, prévia, troca de tema ou sincronização de widgets.

**Aceite.** Misturar opções de categorias distintas apenas pelo JSON. Abrir a página e o menu; conferir que representam os mesmos valores e que alterar AA atualiza também o indicador padrão. Exercitar VSync com modos indisponíveis, herança por jogo, volume pelo controle e persistência após reinício. Abertura e cancelamento de prévia devem preservar configurações; usar valores simulados na prévia. Chave de configuração desconhecida ou referência a painel ausente produz erro com caminho JSON. Publicar no guia a lista dos ajustes registrados, seus tipos e escopos. A entrega 7a cobre AA e volume; a 7b acrescenta VSync; cada nova opção publicável precisa de um binding verificado.

## 10. Contratos de implementação antes de construir os temas oficiais

**Mídia (entregas 2 e 4).** Em game_list_p.h, GameListItemPath hoje cria e escala um QPixmap ao construir a linha. Substituir essa etapa por uma referência à origem codificada. Usar o arquivo do cache game_list quando ele existir e pertencer à entrada. Preservar bytes codificados compartilháveis quando a entrada vier diretamente do loader, o cache estiver desligado, houver ambiguidade entre cópias ou o ID for zero. Separar a extração de metadados pelo worker da decodificação de imagem. O pedido identifica entrada, origem/revisão, dimensão lógica, DPR e enquadramento. A tarefa trabalha a partir da resolução original, limita a saída à dimensão física necessária e preserva proporção. Para cover, recortar após escalar; para contain, mostrar a arte inteira. Formar QPixmap apenas na thread da UI e respeitar cancelamento e orçamento da seção 6. Migrar os consumidores de DecorationRole, inclusive Clássico, antes de remover a miniatura antiga. Respeitar tamanho zero na vista que desativou seus ícones; a capa grande de Sala tem seu próprio tamanho.

**Arte local.** Buscar cover e screenshot em `<dados do usuário>/media/<ID de programa em 16 hexadecimais maiúsculos>/`, nomes `cover.png`, `cover.jpg`, `screenshot.png`, `screenshot.jpg`, nessa prioridade por tipo. ID zero pula essa busca por título. Arquivo ausente ou inválido avança na cadeia de sources. O ícone embutido e o substituto do tema continuam disponíveis offline. Aceite: coleção textual com cache frio, zero decodificações de ícones durante varredura e exibição; em seguida abrir Sala a 150% e conferir com uma imagem de teste retangular que a arte usa detalhe acima de 64 px, preserva proporção e corresponde ao programa selecionado. Repetir com cache desligado.

**Texto, filtro e ordem (2–4).** O modelo fornece papéis estáveis para nome, caminho, tipo, ID e tempo. Delegates escolhem uma ou duas linhas e respeitam os campos de linha do Clássico. Manter Qt::DisplayRole legível para acessibilidade e consumidores existentes; SortRole independe da vista. Busca, favorito e ordenação são estado da sessão. Registrar comandos marcáveis filter-favorites, sort-title e sort-playtime em actions. Favoritos e busca combinam-se por interseção. Usar tempo numérico na ordenação e desempatar por título, caminho e ID. Cabeçalho da árvore e controles planos refletem a ordem ativa. Oferecer sort-recent somente quando houver dado persistido de última execução por entrada. Na projeção, ignorar alterações exclusivamente sob o ramo Favoritos quando a composição dos resultados continuar igual; atualizar pertencimento quando o filtro de favoritos estiver ativo. Medir resets e tempo numa coleção grande antes de substituir chaves persistentes do índice reverso.

**Estilo (2–3).** Partir de surface, text, accent e focus. O gerador também aceita surfaceAlt, border, textMuted, radius (px lógicos) e scrim (cor com alfa). Padrões: misturar surface com text em 8%, 24% e 70% respectivamente, raio 6 e scrim preto a 55% aplicado como gradiente até transparente atrás do texto sobre arte. Resolver uma única vez para QPalette e QSS parametrizado das superfícies do tema, com escopo local para a biblioteca. Clássico conserva suas folhas QSS existentes. Em UpdateUITheme consumir o arquivo uma vez, aplicar a folha no dono correto e limpar estilos locais obsoletos ao trocar. Avaliar a aparência escura pela luminância relativa sRGB da surface efetiva (abaixo de 0,179), inclusive para a barra de título do Windows. Testar controles nativos, diálogos e título da janela alternando um pacote claro e um escuro de ID arbitrário.

**Entrada e movimento (3–4).** O frontend traduz o mapeamento físico do controle para as ações abaixo e fornece a mesma tabela a hints. Preservar orientação e equivalentes dos Joy-Con individuais. Ações sem botão físico dedicado permanecem acessíveis pelo menu navegável.

| Entrada padrão de controle completo | Ação no contexto da biblioteca |
|---|---|
| Direcional ou analógico | Navegar; em slider focado, esquerda/direita ajustam o valor |
| A / B | Confirmar / voltar e devolver foco ao acionador |
| X / Y | Abrir busca com entrada de texto pelo controle / menu contextual com Propriedades |
| L / R | Região de foco anterior / seguinte |
| − / + | Filtros, ordem e variantes / menu com Configurações, painel rápido e Voltar à biblioteca |

A busca deve oferecer teclado na tela acessível pelo controle. Repetir apenas navegação e ajuste contínuo, com primeiro passo imediato, atraso inicial proposto de 350 ms e intervalo de 90 ms. Parar ao soltar, perder foco ou entregar entrada ao jogo. Ler os sticks do handheld do seu próprio controller. Para o fluxo de sofá durante o jogo, exercitar a ação configurada de retorno ao frontend e retomada de foco sem enviar o mesmo comando também ao jogo. Testar em handheld e controle completo. Aparência oferece movimento reduzido Auto/Ligado/Desligado. Em Auto usar preferência de acessibilidade do sistema quando exposta pela versão do Qt/plataforma; na ausência de indicação usar animação normal. Ligado implica seleção e rolagem imediatas.

**Cursor e custo de aplicação (3, 5 e 6).** Guardar o eixo junto ao offset. Restaurar pixels só ao voltar a uma vista de mesmo eixo; na travessia vertical/horizontal revelar o item no ponto de foco da vista de destino. Conectar animações apenas à scrollbar ativa, inclusive no carrossel; parar e desconectar ao trocar vista ou iniciar jogo. No fluxo inteiro de Aplicar das configurações, auditar ConfigureUi e demais chamadores de is_game_list_reload_pending. Comparar valores antigos e novos: mudança de aparência invalida apresentação, coluna altera visibilidade, mudança de diretório ou metadado que exija releitura solicita varredura. Testar pelo diálogo normal com contagem de PopulateAsync em vez de chamar o setter diretamente.

**Capacidades do VSync (7b).** MainWindow já chama VkDeviceInfo::PopulateRecords e fornece vk_device_records ao diálogo. ConfigureGraphics monta device_present_modes a partir de record.vsync_support. Compartilhar a seleção de modos por backend/dispositivo com o binding da seção 9 e tratar registro ausente ou desatualizado pela mesma regra do diálogo. Abrir o menu rápido deve reutilizar os registros disponíveis sem iniciar sondagem Vulkan. Testar troca de dispositivo, backend e opção herdada; as escolhas e a habilitação devem coincidir nas duas superfícies.
