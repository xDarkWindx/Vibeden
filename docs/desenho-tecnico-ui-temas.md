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

Os relatos e pareceres das entregas 1 (1.1 a 1.3, aprovada em `e3ef794`) e 2 (2.2, 2.3, 2.5, 2.6 e 2.8, aprovada em 2.6) estão em `history/desenho-tecnico-ui-temas-record.md`; os fechamentos 2.4 e 2.7 também, depois de usados na 3a; e o relato 3.1 e o parecer 3.2 da 3a, aprovada.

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
