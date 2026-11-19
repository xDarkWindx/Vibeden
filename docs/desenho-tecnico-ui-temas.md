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
| 4 | Grade/lista Estúdio, carrossel Sala, variantes e tamanhos | Com a rede desligada apresentar a mesma coleção como grade com detalhes, lista com detalhes e carrossel. Testar só título/ícone, imagem ausente, clique na sobreposição e troca de tema durante uma entrega de imagem atrasada. |
| 5 | Aparência, migração e pacotes distribuídos | Rodar as nove combinações. Atualizar perfil antigo; reiniciar; remover pacote personalizado; restaurar somente a camada afetada. Criar e editar um pacote fora da árvore de fontes. |
| 6 | Suspensão e desempenho | Windows, mesmo build/save, comparar os três temas e baseline anterior. Registrar mediana de frametime, 1% low e >40 ms/min e memória em idle. Com biblioteca oculta, verificar zero pinturas e novos pedidos após a suspensão e impedir publicação de respostas antigas. Cobrir falha de boot, retorno ao mesmo título e modo janela separada. Aplicar orçamento vigente do projeto antes de mudar padrão. |
| 7 | Painéis personalizados da seção 9 | 7a: AA e volume na página e no menu da barra de status. 7b: VSync com capacidades reais do dispositivo e escopo global/por jogo. Validar sincronização com os controles padrão. |

O primeiro diff pode ser revisado e revertido isoladamente. Só avançar da projeção para o host quando os comandos existentes atuarem no jogo correto em todas as vistas. A validação do documento é de desenho; os números de desempenho e os testes de runtime pertencem à implementação.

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

### Entrega 2.1 Leitor do manifesto e nomes de catálogo

O leitor tipado resolve variantes e faixas de largura. O esquema em `docs/config/theme-v1.schema.json` documenta a forma do manifesto. O leitor também verifica invariantes que dependem da árvore resolvida, como unicidade de IDs e a presença de uma coleção ou host por camada. As três amostras do harness exercitam o formato. A integração com widgets, a descoberta de pacotes e a verificação dos recursos no sistema de arquivos são trabalhos seguintes. O leitor recebe dados em memória e trata referências a imagens como dados.

Para jogos extraídos em pasta, o catálogo usa o título válido retornado pelo loader, o ID real do programa em 16 dígitos hexadecimais quando disponível e, por último, o nome da pasta do `main`. Para um arquivo avulso sem título, usa o nome do arquivo. Preservar o ícone local quando disponível e recorrer ao ícone padrão se ausente. A convenção de mídia local da seção 10 permite complementar a arte pelo ID quando ele estiver disponível.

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

### Entrega 2.7 Fechamento do parecer 2.6 (planejador, 2026-11-19)

Entrega 2 aprovada; falta o Windows. As três deixas conferidas no código (verificado).

| Deixa | Decisão e motivo |
| --- | --- |
| 2.6-D1 esquema sem o vocabulário de `sources` | Feito pelo planejador (mecânica: o leitor já define o comportamento). `pattern` `^(cover\|screenshot\|icon\|package:.+)$` nos três pontos de `sources`; conferido com `jsonschema`: as três fixtures passam, `Cover` e `package:` vazio caem (verificado). |
| 2.6-D2 SVG com `<!DOCTYPE` | Entrega 3, primeiro commit. Aceitar um `<!DOCTYPE svg ...>` simples antes de `<svg`; com subconjunto interno (`[`) recusar, porque permite entidades. Mensagem própria para SVG, sem "4096 pixels". Caso e mutação no `theme-manifest-harness`. |
| 2.6-D3 `package:` só testado em `layout` | Entrega 3, junto de 2.6-D2: um caso em variante e um em breakpoint, com o caminho JSON esperado. |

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

### Entrega 3.0 Recorte da entrega 3 (planejador, 2026-11-19)

**Portão.** A entrega 1 tem o ID do alvo verificado na fronteira de `BootGame` em todas as vistas (harness, relato 1.1); o Windows confirma só o efeito no loader. A 3 começa sem esperar: o host não muda o transporte do ID, e o que derrubaria a decisão é o Windows mostrar outro programa no boot.

**3a (agora), um commit por item:**
1. 2.6-D2 e 2.6-D3 (2.7).
2. Registro fechado de comandos (`src/yuzu/theme/`): ID do formato → `QAction` da janela ou ação persistente de `GameList`, ligada uma vez, índice fonte resolvido na execução (4). Comando sem operação existente (`filter-favorites`, `sort-*`, se for o caso) fica desabilitado, com uma linha de log por pacote, e é listado no relato; entra na 4.
3. `BuildHost` (4): `row`, `column`, `stack`, `actions` nas três apresentações, `libraryHost`, `collection` com as vistas existentes e `search`. `details`, `text`, `image` e `hints` são da 4: não montam nada e dão uma linha de log por pacote.
4. Troca atômica em `MainWindow` (4): construir oculto, encaixar o mesmo `GameList`, `deleteLater` da árvore antiga, restaurar o cursor; erro conserva a janela anterior e mostra o caminho JSON.
5. Clássico como dado no QRC, reproduzindo a janela atual; `DiscoverPackages` nos dados do usuário (7). Escolha: preferência `ThemeChoice` versionada só com o padrão `classic` e sem migração (a migração e Aparência são a 5), mais "Recarregar tema" no menu Exibir.
6. Recursos só pelo mapa de 2.3-D2; leitura com formato fixo (2.3-D6); log da pasta listada e da raiz resolvida por pacote (2.3-D5).

**Testes da 3a** (`qt-library-harness`, cada um com mutação): a demonstração da seção 1 por JSON (ações em coluna, botões em menu, busca sob a grade, grade → carrossel); clique, atalho e menu acionam o comando uma vez; `PopulateAsync` sem incremento; nenhum widget órfão nem conexão repetida depois de duas trocas; foco e seleção mantidos; pacote inválido conserva a janela.

**3b (depois da revisão da 3a):** `ControllerNavigation` para o controle focado, prévia e Cancelar, escala de 150% e tradução (8, linha 3).

### Futuro: vídeo e efeitos sobre mídia (aberto, sem pedido; usuário, 2026-11-19)

Fora da v1. Lugar: depois da entrega 4 (provedor de mídia da seção 10), como formato 1.1. Rascunho do planejador, ainda sem revisão.

- **Folha `video`** (biblioteca): `source` só `package:<caminho>`, validado como os ícones (contido, com teto de bytes, de duração e de resolução); `loop`, `fit`, sem áudio na v1.1. O retângulo é o do nó: para não cobrir o fundo todo, basta pôr a folha num contêiner ou num `stack` com o tamanho desejado, sem gramática nova de posição.
- **`effects`** em `image` e `video`, lista ordenada e fechada: `fade` (máscara em gradiente nas bordas: lados e largura em px lógicos), `fog` (cor com alfa em gradiente, generalizando o `scrim` da seção 10), `dim` e `desaturate` (0 a 1), `tint` (cor e força), `blur` (raio limitado). Valor fora da faixa é erro com caminho JSON.
- **Custo:** quadro limitado a 30 por segundo e à resolução física do retângulo; `blur` por redução e ampliação, não por filtro de pixel; nada de `QGraphicsEffect` por quadro. Com a biblioteca oculta ou o jogo aberto, o decodificador para e libera memória (seção 6); movimento reduzido mostra o primeiro quadro parado. Medida na entrega 6: idle e memória contra o mesmo tema sem vídeo.
- **Fallback:** vídeo ausente, inválido ou sem decodificador cai na imagem seguinte da cadeia ou na cor, com uma linha de log.
- **A decidir antes do desenho fechado:** a dependência nova (`Qt6Multimedia` e o backend de vídeo no Windows), o formato aceito e o teto de duração.
- **Pacote de exemplo:** o tema da casa, no tom do README, com um loop **original** feito para o projeto (vai na release, então sem conteúdo de terceiros nem rosto de pessoa real). Clipes de terceiros ficam na pasta `themes/` do usuário.
- **Aceite:** o vídeo do Will Smith comendo macarrão, em loop, mudo, num retângulo à direita da grade, com `fade` nas bordas e `fog` atrás do título; pausado e liberado durante o jogo; a mesma tela com o arquivo apagado mostra a imagem de fallback.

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
