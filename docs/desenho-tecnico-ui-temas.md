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
| 4b | Widgets visuais, Estúdio, Sala e Vitrine | entregue (relato 4b.8) |
| 5 | Aparência, migração e pacotes distribuídos | Rodar as nove combinações. Atualizar perfil antigo; reiniciar; remover pacote personalizado; restaurar somente a camada afetada. Criar e editar um pacote fora da árvore de fontes. |
| 6 | Suspensão e desempenho | Windows, mesmo build/save, comparar os três temas e baseline anterior. Registrar mediana de frametime, 1% low e >40 ms/min e memória em idle. Com biblioteca oculta, verificar zero pinturas e novos pedidos após a suspensão e impedir publicação de respostas antigas. Cobrir falha de boot, retorno ao mesmo título e modo janela separada. Aplicar orçamento vigente do projeto antes de mudar padrão. |
| 7 | Painéis personalizados da seção 9 | 7a: AA e volume na página e no menu da barra de status. 7b: VSync com capacidades reais do dispositivo e escopo global/por jogo. Validar sincronização com os controles padrão. |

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

Os campos são independentes e opcionais. A imagem fica ao lado do JSON, em PNG ou JPEG. O arquivo específico da cópia tem precedência por campo sobre o arquivo por ID. Depois vêm os metadados do loader. Para jogos abertos pelo `main` sem título, mostrar o ID real do programa quando disponível. Se o ID for zero, usar o nome da pasta. Para o ícone, usar o padrão quando nenhuma imagem estiver disponível. Atualize a lista de jogos após editar o arquivo. Os campos só afetam a apresentação do catálogo. O boot e a configuração por jogo continuam usando o caminho e o ID da entrada.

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

### Entrega 4.0e Carregar o que der, e o padrão seguro no resto (usuário, 2026-11-19)

Política de carga dos pacotes, valendo a partir da entrega 4 (até lá, o leitor recusa como hoje):

- **Valor com leitura segura é corrigido, não recusado:** número fora da faixa vai ao limite mais próximo (`neighborScale`, `overlap`, `visibleNeighbors`, `tilt`, tamanhos, raios, alfas); `minSize` acima de `maxSize` vale o máximo. Cada correção dá uma linha de log com arquivo, caminho JSON, valor lido e valor usado, e um contador por pacote que Aparência mostra.
- **Sem leitura segura, recusa:** tipo errado, enumeração desconhecida, ID repetido, cardinalidade (`libraryHost`, `collection`), `order` incompleto, versão futura, recurso fora da pasta, imagem ou fonte inválida. Aí vale a cadeia de padrão seguro: na troca, a composição anterior fica; na abertura, a camada afetada cai no Clássico embutido; se o próprio Clássico falhar, a janela de antes do tema (a `GameList` direto na janela), com erro no log. Recurso opcional ausente segue a cadeia de mídia, sem recusar o pacote.
- **Teste:** os casos de recusa do `theme-manifest-harness` que viram correção (`neighborScale` 0, `overlap` 1) passam a conferir o valor usado e a linha de log; os outros continuam recusados.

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

### Entrega 4.2 Prioridade das fontes de metadados (em desenho; usuário, 2026-11-19)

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

## 9. Telas personalizadas e menus de ajustes na barra de status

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
