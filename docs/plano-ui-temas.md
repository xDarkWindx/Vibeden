# Vibeden · Redesenho do frontend Qt e temas da biblioteca

Proposta para revisão, a partir de dev em `339bbb63`. O escopo é o frontend desktop. ES-DE inspira a liberdade de composição. O formato de temas é próprio do Vibeden.

## 1. Uma interface, três conjuntos instalados

Manter duas janelas principais obrigaria cada mudança em menus, atalhos, foco e ciclo do jogo a funcionar duas vezes. A proposta usa uma janela principal e entrega a aparência legada como **Clássico**, além dos dois conjuntos novos. Cada conjunto fornece um tema de interface e um tema de biblioteca, selecionáveis individualmente. Os nomes são de trabalho.

| Conjunto | Interface | Biblioteca | Uso de referência |
|---|---|---|---|
| Clássico | Menus, barra de status, densidade e cores familiares. Respeita a preferência clara/escura existente. | Árvore, pastas, cabeçalhos, colunas e busca. Na migração, respeita também a vista anterior de grade ou carrossel. | Quem atualiza encontra os comandos e a organização que já conhece. |
| Estúdio | Barra de ações compacta, filtros acessíveis pelo teclado e painel lateral recolhível. | Grade redimensionável de capas e detalhes ao lado da seleção. Em janela estreita os detalhes abrem sob demanda. | Organizar uma coleção com mouse e teclado. |
| Sala | Navegação enxuta, foco destacado, texto legível à distância e comandos do controle no rodapé. | Arte de fundo, título e ação principal sobre uma faixa de capas. Usa o ícone do jogo quando falta arte. | Abrir, jogar e voltar à coleção inteiramente pelo controle. |

Em *Configurações → Aparência*, oferecer **Interface**, **Biblioteca**, **Pré-visualizar** e **Aplicar**. Aplicar um conjunto muda os dois seletores de uma vez. O tema da biblioteca herda fonte, cores e foco da interface por padrão. Um pacote pode definir cores locais para texto sobre arte. A preferência do usuário por movimento reduzido prevalece nas duas camadas.

## 2. Composição e comportamento

Desenho das regiões propostas para a mesma seleção:

```text
Estúdio                                 Sala
┌────────────────────────────────┐      ┌────────────────────────────────┐
│ Biblioteca   Buscar…   Filtros │      │ Arte do jogo                   │
├───────────────────┬────────────┤      │                                │
│ Capa  Capa  Capa  │ Seleção    │      │ Título da seleção              │
│ Capa [Capa] Capa  │ Ícone      │      │ [Jogar]                        │
│ Capa  Capa  Capa  │ [Jogar]    │      ├────────────────────────────────┤
│                   │ Detalhes   │      │ Capa  Capa  [Capa]  Capa  Capa │
└───────────────────┴────────────┘      └────────────────────────────────┘
```

O frontend mantém um catálogo, a seleção, os filtros e as ações. A identidade da entrada combina o identificador disponível e a origem para distinguir cópias do mesmo título. Ao trocar de tema ou voltar do jogo, restaurar seleção, foco e posição pela entrada. Se ela tiver sumido durante uma atualização do catálogo, selecionar a próxima entrada visível. Uma coleção vazia oferece *Adicionar pasta* em todos os temas.

Na base consultada, `src/yuzu/game/game_list.cpp` já liga árvore, grade e carrossel ao mesmo modelo. Reaproveitar essas vistas em regiões configuráveis e instanciar sob demanda as necessárias à composição ativa. Na primeira etapa, inventariar as ações atualmente acessíveis por cada vista, inclusive propriedades e menu de contexto. Encaminhar cliques, Enter e confirmação do controle para as ações existentes. Busca, filtros e configurações devem permanecer alcançáveis também quando um layout compacto os reúne em um menu.

Em `src/yuzu/main_window.cpp`, usar `UpdateUITheme` como ponto de integração para paleta, ícones e estilos Qt. Em `src/yuzu/configuration/configure_ui.cpp`, substituir o seletor único pelos dois seletores. O jogo, a superfície de renderização e a coleta de métricas têm ciclo próprio. O tema pode mudar o desenho do overlay dentro de limites de legibilidade. A mudança de aparência preserva as opções e o significado dos contadores.

### Conteúdo mínimo da biblioteca

Os três conjuntos oficiais devem funcionar offline com os metadados locais. Para NUP, o catálogo aproveita o loader existente em `src/core/loader/nup.cpp`. Ele lê o título do NACP, o ícone quando presente e o identificador do programa. O tema consome a entrada do catálogo. Alternar de estilo não reabre o pacote. Se faltar o título, usar o nome do arquivo. Se faltar o ícone, manter a entrada selecionável pelo texto.

As duas referências visuais definem um teste simples. Apresentar a mesma coleção como grade clara de ícones com painel lateral e como lista escura de títulos com detalhes da seleção. Escolher claro ou escuro independentemente de grade ou lista. A arte quadrada mantém sua proporção. Captura, sinopse, gênero e avaliação são opcionais. Se um valor faltar, recolher o componente com seu rótulo e espaçamento. Quando houver só título e ícone, ambos os estilos ainda oferecem seleção visível e a ação de jogar. Validar essas duas composições a partir de arquivos de tema com a rede desligada.

### Referência para Sala · carrossel em profundidade

O exemplo de Braid mostra a coleção e o título no alto, o jogo selecionado grande à esquerda e uma sequência de capas parcialmente sobrepostas, cada vez menores à direita. O rodapé reúne os comandos do controle. Para permitir essa composição, o tema configura no carrossel a posição do foco na faixa, a sobreposição e a escala dos vizinhos conforme a distância à seleção. Desenhar o item em foco por último e usar a mesma ordem ao identificar um clique na área sobreposta.

Critério de aceite: pelo arquivo de tema, alternar entre a faixa plana e a composição em profundidade, mantendo a entrada selecionada. Com apenas o ícone quadrado e o título do NUP, preservar a proporção da imagem e usar um fundo do tema. Exibir dados adicionais somente quando disponíveis. Com movimento reduzido, a navegação muda o destaque imediatamente e mantém a hierarquia de tamanhos.

## 3. Contrato do arquivo de tema

Proposta v1: cada pasta em `<diretório de dados do usuário>/themes/` contém `theme.json` e, opcionalmente, imagens, fontes e ícones locais. O pacote declara `ui`, `library` ou ambos. O mesmo leitor carrega os três conjuntos oficiais e as criações do usuário. Em Aparência, *Criar cópia editável* gera um identificador novo, grava a cópia na pasta gravável e oferece *Abrir pasta* e *Recarregar prévia*.

Exemplo de arquivo completo proposto para uma biblioteca personalizada. O autor pode mudar a composição mesmo sem fornecer imagens.

```json
{
  "formatVersion": 1,
  "id": "minha-estante",
  "name": "Minha estante",
  "library": {
    "layout": {
      "type": "column",
      "children": [
        { "type": "search" },
        {
          "type": "row",
          "children": [
            { "type": "collection", "view": "grid", "grow": 2 },
            { "type": "details", "grow": 1 }
          ]
        }
      ]
    }
  }
}
```

A gramática inicial admite linhas, colunas e camadas, com folhas para busca, coleção, arte, detalhes e ações registradas. Cada layout tem uma única coleção navegável. Tamanhos usam proporção ou limites em unidades independentes de DPI. O frontend resolve foco pela ordem visual e usa seus textos traduzidos para ações. Para um tema só de interface, o bloco `ui` oferece papéis de cor como `surface`, `text`, `accent` e `focus`, tipografia, densidade, ícones e posições predefinidas de barras. Campos omitidos recebem os padrões publicados no esquema v1. Entregar junto o esquema, o catálogo de componentes e os três arquivos oficiais comentados em um guia separado do JSON.

Ler e validar o pacote inteiro antes de exibi-lo. Informar arquivo, campo e motivo para versão desconhecida, componente inválido, ID duplicado ou recurso fora da pasta. Restringir os recursos a formatos locais suportados, com limites de tamanho e dimensões antes da decodificação. O formato é declarativo, sem execução de scripts. Uma imagem opcional ausente recebe substituto. Uma configuração estrutural inválida mantém a última combinação válida. Só *Aplicar* persiste a escolha. Se um pacote salvo desaparecer, recuperar apenas a camada afetada com Clássico e indicar o motivo em Aparência.

## 4. Etapas e critérios de saída

| Etapa | Entrega verificável | Critério para avançar |
|---|---|---|
| 1. Registrar o comportamento atual | Mapa de ações, atalhos, diretórios, colunas, ordenação, escala, telas pequenas e modos de janela. Baseline com uma coleção real e outra grande. | Conseguir reproduzir abrir, filtrar, iniciar, encerrar e voltar à mesma entrada. Registrar tempo de abertura, memória e fluidez de navegação. |
| 2. Isolar estado e apresentar Clássico | Uma janela Qt, ações comuns e estado da biblioteca independente da vista. Migrar configurações antigas uma vez e preservar as preferências legadas. | Uma atualização conserva diretórios, vista, colunas, atalhos e estilo anterior onde representável. Clássico reproduz o fluxo registrado na etapa 1. |
| 3. Implementar o formato e Aparência | Leitor v1, recursos, dois seletores, prévia, persistência e recuperação. | Criar pela interface um tema de uma camada, editar o JSON, recarregar e reiniciar. Um erro no arquivo mostra a causa e preserva a combinação válida. |
| 4. Fechar Estúdio e Sala | Dois pacotes oficiais além de Clássico. Biblioteca, configurações e menus usam a mesma linguagem visual. | Exercitar as nove combinações de interface e biblioteca. Cobrir teclado, mouse, controle, escala alta, título longo, jogo sem capa, coleção vazia e duas entradas do mesmo título. |
| 5. Validar custo e liberar | Medição comparativa no Windows, decisão de padrão e guia do autor. | A/B no mesmo build e save entre Clássico e cada conjunto. Comparar também com a referência anterior à mudança para detectar custo comum aos três. Registrar tempo de quadro, 1% low, quadros acima de 40 ms/min e consumo de memória. Aplicar os orçamentos do projeto antes de mudar o padrão. |
| Painéis personalizados (entrega técnica 7) | Página e menu da barra de status definidos no mesmo JSON. Primeiro AA e volume, depois VSync com capacidades do dispositivo. | Os ajustes refletem os valores dos controles padrão, respeitam o escopo e funcionam pelo controle. |

Durante a navegação, carregar primeiro as capas visíveis e limitar a memória de imagens decodificadas. Associar cada pedido à seleção e à geração do tema, para que uma resposta atrasada não substitua a imagem atual. Ao iniciar o jogo, suspender animações da biblioteca, cancelar trabalho pendente e impedir novas decodificações em segundo plano. Verificar na captura que as contagens de pinturas e pedidos da biblioteca oculta param de avançar. Ao voltar, reativar só a vista selecionada.

Proposta de distribuição: instalações existentes começam em Clássico. Instalações novas podem começar em Estúdio após a validação. O primeiro marco de revisão é uma demonstração curta no mesmo build: aplicar a interface Clássico com biblioteca Sala, iniciar o jogo por controle, voltar à mesma seleção e trocar para Estúdio sem reindexar a coleção.

## 5. O que três temas do ES-DE acrescentam ao desenho

Consultei o catálogo e o XML principal de cada tema. As observações abaixo tratam da estrutura declarada nos arquivos. [Catálogo oficial](https://gitlab.com/es-de/themes/themes-list/-/blob/master/themes.json)

| Tema | Evidência no tema | Decisão para o Vibeden |
|---|---|---|
| Adroit | As variantes Grid e GridLogos carregam o mesmo arquivo de grade. List e ListNoArt carregam o mesmo arquivo de lista. | Dar nome aos layouts e permitir que variantes escolham a mídia e a visibilidade da arte. Uma lista puramente textual deve poder dispensar o carregamento de imagens. [Arquivo do Adroit](https://github.com/RickAndTired/adroit-es-de/blob/HEAD/theme.xml) |
| Art Book Next | Há variantes com capa, captura e logotipo, inclusive uma prioridade declarada de capa seguida de captura. Fontes e cores são compartilhadas entre vistas. | Cada região de imagem declara uma sequência de fontes e seu enquadramento. O frontend informa quais mídias existem para a seleção. O ícone já disponível e um substituto do pacote fecham a cadeia. [Arquivo do Art Book Next](https://github.com/anthonycaccese/art-book-next-es-de/blob/HEAD/theme.xml) |
| Canvas | Há grade detalhada com painel em lados opostos e ajustes específicos para várias proporções de tela. | Permitir reordenar regiões identificadas e definir ajustes por largura útil da janela em unidades lógicas. A mesma composição deve funcionar em janela estreita, tela cheia e escala de 150%. [Arquivo do Canvas](https://github.com/Siddy212/canvas-es-de/blob/HEAD/theme.xml) |

### Extensão proposta ao contrato v1

O arquivo simples da seção 3 continua válido. Temas maiores podem dar IDs às regiões do layout, oferecer variantes nomeadas e agrupar ajustes de tamanho. Uma variante altera propriedades de regiões existentes por ID. Por exemplo, Estúdio pode oferecer *Capas* e *Só títulos* sobre a mesma grade. A seleção da variante pertence àquela biblioteca e pode ser restaurada ao voltar a ela.

Resolver primeiro os valores herdados da interface, depois a biblioteca e sua variante, depois o ajuste de largura e por fim as preferências de acessibilidade. Recalcular a composição apenas quando mudar uma dessas entradas. A mudança do jogo selecionado atualiza o conteúdo das regiões. Ao redimensionar, mover o mesmo painel de detalhes preserva seleção e foco. Enquanto um pacote couber confortavelmente em um JSON, os layouts nomeados podem viver no próprio arquivo. O uso de vários arquivos locais pode entrar depois, preservando os mesmos identificadores.

**Prova de flexibilidade antes de fechar o formato.** Com um único pacote Estúdio, trocar capas por títulos e conferir que a vista textual pede zero imagens de jogos. Com Sala, selecionar um jogo que só tem ícone e verificar que arte e título continuam legíveis. Reduzir a largura até os detalhes mudarem de posição, repetir com escala de 150% e abrir o mesmo título pelo controle. Executar esses casos com a interface Clássico também. Se for necessária uma condição no C++ para o nome de um tema, rever o componente ou o contrato antes de publicar a v1.
