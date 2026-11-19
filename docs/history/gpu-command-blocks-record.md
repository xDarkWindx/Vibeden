# Registro de `gpu-command-blocks.md`

Seções movidas de `docs/gpu-command-blocks.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/gpu-command-blocks.md -->

## 1. Fluxo e donos

```mermaid
flowchart TD
    A["Frente · fetch exato, decode, macros e estado frontal"] --> B{"Trecho inteiro reconhecido e elegível?"}
    B -->|sim| C["Uma entrada no anel · programa retido e argumentos desta ocorrência"]
    B -->|não| D["Entradas usuais do split"]
    C --> E["Trás · aplica os métodos em ordem"]
    D --> E
    E --> F["Caches e scheduler · efeitos e submissão"]
    E -. "etapa posterior" .-> G["Worker · prepara dados de um segmento imutável"]
    G --> F
```

As regras e os dados do programa pertencem a um núcleo puro. O caso de uso decide formar, reconhecer, validar e executar um bloco. Os adaptadores conhecem a engine, o anel, os caches ou Vulkan. A composição liga política e diagnóstico. No núcleo cabem valores, vetores contíguos e motivos de recusa. Os tipos do backend e os locks ficam com seus donos. [Camadas, dados e propriedade](../draw-path-plan.md#31-camadas-concêntricas-e-direção-das-dependências) · [Contratos de memória, ordem e apresentação](../architecture-plan.md#22-contratos)

| Dado | Dono e validade |
| --- | --- |
| Programa | Cache por sessão e domínio da engine. Guarda operações, posições dos argumentos e condições de entrada. Um identificador contém domínio, slot e geração. Uma entrada publicada retém a versão até o consumo. Evicção ou wrap só reciclam slots livres de referências. |
| Ocorrência | A frente copia os argumentos exatos para armazenamento do anel ou arena limitada com a mesma vida. Cada ocorrência leva a configuração de shadow e os limites do trecho. A publicação entrega programa e argumentos completos à trás. |
| Estado e recursos | A frente mantém seu espelho conforme as regras atuais. A trás aplica shadow, dirty flags e efeitos pelos mesmos primitivos do executor. Os caches possuem buffers, views e gerações. Um worker recebe apenas dados já publicados e recursos com vida garantida até o ponto de consumo apropriado. |

A política L4 proposta é selecionada na composição do canal. Em `off`, usar a entrada atual, sem construir chaves, consultar cache de programas nem ligar worker. Medir o custo residual dessa seleção. Em `observe`, formar candidatos só sob diagnóstico. Em `verify`, confrontar resultados puros com o executor de referência. Habilitar execução experimental apenas para a família revisada. Os nomes são de desenho. O commit que introduzir a política registra opções, origem no log e destino em `env-switches.md`.

## 2. Primeiro bloco executável

**Fronteira proposta.** Observar os métodos 3D já decodificados, depois da obtenção exata das palavras por `DmaPusher::ProcessGpuWrittenEntry` quando aplicável e da decisão de `Maxwell3D::FrontWrite` sobre o que a trás deve receber. Incluir tanto o envio direto elegível quanto o produzido por macro, identificando a origem na sonda. `ProcessCommandsImpl` continua dono dos cabeçalhos, do subcanal, das contagens e de pacotes que atravessam uma entrada. `FrontRunMacro` continua executando a macro uma vez. Tomar a decisão de elegibilidade no adaptador que conhece a engine. Manter a posição em palavras de origem para o diagnóstico e os observadores de comandos. Se um observador ou modo de captura exigir o registro individual, executar as entradas usuais e contar o motivo. Assim, o experimento mede o que de fato chega ao anel. A futura compilação do próprio decode exigiria outro portão.

**Algoritmo.** Segmentar por canal e engine, a partir de uma fronteira reproduzível. No piloto, aceitar sequências escalares completas de escrita 3D com semântica modelada, incluindo origem e `is_last_call` quando relevantes. Terminar o trecho antes de método executável, macro com leitura, multiword parcial, troca de engine, submissão, espera, publicação observável ou limite de capacidade. Examinar também comprimentos curtos. As corridas simples de DP0 tinham média de 2,2 escritas. A sonda precisa mostrar que os limites deixam trabalho suficiente.

1. Na primeira ocorrência, executar o caminho usual e registrar a forma dos métodos, seus modos e os argumentos consumidos. Valor que escolhe o método, a quantidade de palavras ou um efeito integra a forma ou encerra o trecho. Os demais valores ocupam posições de parâmetro.
2. Nas repetições, o hash localiza candidatos. Comparar a forma completa e as precondições antes de publicar. Colisão, origem ambígua, limite, geração divergente ou condição desconhecida devolvem o trecho ao fluxo usual. Validar contra palavras obtidas nesta ocorrência. Um endereço virtual ou um bitmap de página limpa não bastam para recuperar comandos.
3. Compilar para bytecode interno limitado cujas operações chamam os mesmos primitivos de aplicação de estado. Inicialmente cada escrita mantém sua posição. Só fundir duas escritas após provar que nenhum observador, inclusive dirty flags, shadow replay, sink ou draw diferido, distingue os estados intermediários. Se uma escrita puder disparar um draw diferido, cortar antes dela.
4. Publicar em ordem no mesmo anel de `GpuSplit`. Antes de qualquer operação que observe uma posição, drene, publique ou mude de canal, liberar o prefixo pendente. Um observador que precise de posição interna obriga a dividir o bloco. Reservar espaço e validar todas as condições antes do primeiro efeito. Depois de iniciada a aplicação, cada operação tem uma única execução. Falha do dispositivo ou exceção segue o erro original, sem replay do prefixo.

**Exemplo de revisão.** Três métodos de estado elegíveis antecedem um draw. A segunda ocorrência tem os mesmos três métodos e argumentos diferentes. O bloco reutiliza o programa e envia os três argumentos novos. O draw passa pela entrada existente e observa os três resultados. Se, na terceira ocorrência, houver um report entre a segunda e a terceira escrita, o report encerra o prefixo e vê o estado daquele ponto. O replay diferencial deve detectar tanto a perda desse report quanto sua emissão dupla.

**Limites propostos para o piloto.** Até 32 métodos por candidato, 256 programas e 1 MiB de armazenamento de programas por canal, dentro de um teto de 8 MiB por sessão. Aplicar o menor limite e contar as recusas. A memória das ocorrências em voo também tem teto, dado pelo anel ou por uma arena pré-reservada. Sob pressão, fechar o prefixo e usar o caminho usual antes de adquirir recursos adicionais. Esses valores são parâmetros de experimento. Medir ocupação, evicções, bytes por quadro e custo de comparar as formas antes de aumentá-los.

## 3. Extensões independentes e suas condições

**Dependências entre produtores e consumidores.** Reaproveitar a declaração de efeitos ED e o levantamento do Lichii na seção 0 do roteiro. Para macro de estado elegível, o plano vigente conta primeiro a cobertura de `AnalyzeEffects`. Executá-la em ordem na trás e aguardar seu resultado na primeira leitura dependente é um caminho próprio, inclusive se o bytecode for encerrado. Para outros produtores, a declaração acompanha a publicação do trabalho e identifica espaço, faixa física conhecida ou escrita indeterminada, posição e condição de visibilidade. Cobrir alias, remap, sobreposição parcial e todas as escritas anteriores relevantes. A primeira escrita de um draw precisa estar representada antes de a frente decidir. Faixa de imagem ou escritor indeterminado exige encaminhamento ao dono. Onde o caminho atual carece de prova de visibilidade da imagem, excluir o caso da aceleração e manter MD-B1 aberto. A concordância entre dois leitores com a mesma lacuna não prova correção. [Levantamento e ordem de MD](../performance-roadmap.md) · [Primeira escrita, imagens e MD-B1](../draw-path-plan.md#282-parecer-dos-deltas-de-md-b1-e-c3-b1-sobre-32264541-revisor-2026-11-17)

Passar pela posição do anel prova consumo na CPU do host. Quando a placa produz os bytes, também são necessários o tick da transferência, a cobertura de bytes e a validade até a leitura. O dono da coerência publica a conclusão. A frente só usa resultados publicados. Ao aguardar, solta os recursos necessários ao produtor e estaciona apenas o canal dependente quando o protocolo permitir. Uma decisão de fluxo ou uma leitura do guest encerra o avanço especulativo. Escritas concorrentes da CPU exigem captura sincronizada ou caminho exato. Comparar gerações após um acesso concorrente não torna esse acesso seguro. Preservar W1 e P0, o corte das listas, os fences de apresentação e o padrão de promoção de MD enquanto MD-B1 estiver aberto. [Consumidor de listas](../gpu-produced-data-plan.md) · [Princípios do projeto](../../AGENTS.md)

**Segmentos de draws (PD-2).** Só abrir a etapa se, depois da primeira mudança medida, o preparo ainda dominar o quadro. A trás resolve o estado e fecha um segmento no primeiro efeito não representado, query, dependência de leitura após escrita, troca de render pass ou limite. Um worker começa preparando descritores em memória privada a partir de uma foto imutável, com handles geracionais retidos. A trás junta resultados por número de sequência e continua dona das barreiras, queries, caches mutáveis e submissão. Revalidar recursos antes do primeiro efeito. Na falta, reconstruir o segmento pelo caminho usual. Se um recurso de GPU já foi submetido, sua retenção vai até o fence do uso. Limitar a fila e executar em série sob pressão. Cancelamento de canal invalida a sessão, esvazia trabalho pendente e libera recursos em voo no marco correto. Gravação Vulkan paralela é uma extensão posterior com pools por thread e contrato próprio. [Pacotes, segmentação e limites de PD](../draw-path-plan.md#241-o-que-os-recomps-do-mesmo-jogo-fazem-levantamento-de-leitura-2026-11-16-longshot-01d3ee79-nx2navi-52569592-relato-de-subagente-não-conferido-por-mim)

## 4. Medida, verificação e decisões

| Etapa | O que executar | Critério para avançar ou encerrar |
| --- | --- | --- |
| Sonda de recorrência | No executor atual, histograma limitado de formas completas, comprimentos, quebras e origem. Amostrar CPU exclusiva de decode, publicação, despacho e aplicação separadamente. Comparar o custo com sonda desligada. | Escolher uma família pelo tempo removível por quadro depois do custo de reconhecer e copiar os argumentos. Excluir o tempo dos efeitos que continuarão rodando. Se nem o teto plausível chegar a 3 ms na sacada, encerrar o bytecode e seguir a contagem das macros. |
| Piloto de uma família | Reproduzir entradas capturadas e comparar estado final e sequência de efeitos emitidos em dois executores isolados. No jogo, comparar planos puros partindo da mesma entrada e aplicar só um deles. | Zero diferenças no corpus dirigido e primeira divergência identificável por posição, forma, guarda e motivo. A imagem precisa continuar certa, inclusive folhagem e brilho do Ocarina, chão do Bananza e praça do FE. |
| Resultado no Windows | Release aquecido, mesma cena, câmera, mods e nível 1, 60 s parado, draws por quadro comparáveis. Medir também andando no Zelda para a cauda. Usar `perf_report.py`, a rodada padrão guardada e o braço alternativo no mesmo build quando mudar um padrão. | Critério proposto do piloto: pelo menos 3 ms de ganho no tempo médio por quadro na sacada, acima da variação entre sessões e com melhora da cauda. Ler 1% low e quadros acima de 40/50/100 ms por minuto, tempo de trás ociosa, espera da frente e custo em modo desligado. Medir FE, Bananza e a folga do Pokopia a 60 FPS segundo o orçamento de 3% por item e 10% cumulativo por jogo. |
| Dependências e segmentos | Entregas separadas e desligáveis. No primeiro caso, medir quais esperas saíram do caminho crítico. No segundo, medir preparo, espera na junta, memória retida e custo no worker. | Repetir ganhos de quadro e correção com a mesma carga. A meta de produto continua ~19,4 ms na sacada e 1% low ≥25 FPS no trecho jogado. Nenhuma estimativa de tempo economizado por thread é somada ao FPS. |

**Casos dirigidos para o revisor.** Estender os harnesses de frame-stats e de listas onde já há fixtures. Na integração exercitar o fetch real, o anel e a recuperação na mesma entrada. Para cada linha, a mutação correspondente deve falhar.

| Caso | Falha que o teste deve revelar |
| --- | --- |
| Mesma forma com argumentos novos, colisão de hash, troca de modo de shadow, limite entre pacotes | Palavra antiga, continuação perdida ou estado frontal e traseiro divergente |
| Escrita repetida com report, query ou draw diferido intermediário | Efeito omitido, duplicado ou fora de ordem |
| Reescrita CPU/GPU e remap ABA no mesmo endereço, primeiro draw que escreve SSBO, imagem alias e cópia parcial | Comando ou leitura aceitos antes de o produtor tornar os bytes atuais visíveis |
| Anel cheio, consumidor atrasado, evicção e reutilização de slot, teardown durante trabalho pendente | Espera segurando recurso do produtor, uso após liberação, prefixo executado duas vezes |
| Consumidor de outro canal, fence tardio e mudança de geração entre preparo e emissão | Publicação adiantada ou reuso de recurso ainda em voo |

**O que aproveitamos.** A tabela ED alimenta os limites de bloco e as dependências. O bytecode avalia ST-1 em uma família observada. DP0 fornece o controle para distinguir reuso de estado e de sequência. PD-2 consome a fronteira de pacotes quando a medida justificar. LW-2 continua candidato para cópias no produtor. Cache de descritores do FE, memória unificada e compilação nativa do bytecode ficam fora do piloto para que um ganho tenha uma causa identificável. A primeira decisão do revisor é se as condições de corte preservam todos os observadores de posição e de estado. [Plano do draw](../draw-path-plan.md) · [Método de medição](../measurement.md) · [Orçamento e candidatos](../perf-ledger.md)

<!-- moved from docs/gpu-command-blocks.md (closed evaluation consolidated into record, 2026-11-19) -->

# Recompilação de blocos de comandos da GPU

| Família | Estado | Decisão |
| --- | --- | --- |
| Escritas 3D escalares de estado puro | `encerrado` | A evidência guardada dispensa a sonda de recorrência e o piloto de bytecode para esta família. |

## 5. Leitura do anel e decisão

O rascunho de `f1bd9f0` propôs agrupar escritas já filtradas pela frente e parar antes de qualquer efeito executável. O ganho teria de alcançar 3 ms por quadro na sacada. As partidas guardadas já mostram o tamanho das corridas e dão uma estimativa do custo disponível. O desenho original fica no [registro, seções 1 a 4](history/gpu-command-blocks-record.md).

| Janela do Ocarina, estatísticas completas | Escritas de macro 3D não executáveis enviadas/s | Corridas/s | Escritas/corrida | FPS do CSV | Parcela estimada a 35 ns/escrita |
| --- | ---: | ---: | ---: | ---: | ---: |
| Andando, `084040`, relatório 20, 94,77–98,79 s | 686.239 | 317.126 | 2,16 | 21,5 (86 quadros) | 1,12 ms/quadro |
| Sacada, `173140`, relatório 14, 72,39–76,39 s | 883.010 | 397.724 | 2,22 | 17,3 (69 quadros) | 1,79 ms/quadro |
| Sacada, `091203`, relatórios 18–22, 86,16–106,19 s | 888.163 | 400.695 | 2,22 | 17,4 (347 quadros) | ~1,79 ms/quadro |

**Conferência em outro build.** Na partida `091203` (`6d70cdc`, nível completo), a média das taxas foi ponderada pela duração dos cinco relatórios consecutivos. O FPS vem do recorte explícito do CSV nos mesmos segundos. O método `0x586` variou de 35 a 37 ns e o `0x8e2` de 31 a 32 ns. Aplicar até 37 ns a todas as escritas dá ~1,9 ms/quadro. São custos representativos de dois métodos. A distribuição completa de custo da família e a economia líquida do agrupamento continuam sem medida direta. [Log e CSV da conferência](logs/2026-11-16-quietas-6d70cdc/)

**Medido.** Em `084040`, 17,2% das **escritas** caem em corridas de uma palavra, 62,7% em duas ou três, 17,1% em quatro a sete e 3,0% em oito ou mais. Mesmo se toda corrida virasse uma entrada, ainda seriam 317 mil entradas/s para publicar e consumir. RR1 é uma comparação independente na própria sacada. Seu lote de atalhos para escritas, uniformes e reports deu 45,9 ms com e sem, no nível 1. [Rodada andando](logs/2026-11-17-varredura-c41dc51/) · [Rodada da sacada e braços de RR1](logs/2026-11-16-lados-12bc77a/) · [Leitura de RR1, seção 25](draw-path-plan.md)

**Estimativa.** Multiplicar escritas/s por 35 ns e dividir pelos quadros/s. Com os 16 FPS aproximados do parecer, o resultado andando é 1,50 ms. O CSV da mesma janela dá os 1,12 ms da tabela. Os 35 ns representam dois métodos frequentes na trás (`0x586` e `0x8e2`, 38 e 30 ns andando). A temporização por método reúne entradas escalares de mais de uma origem. A contagem de corridas cobre escritas de macro. O custo de publicação na frente, o restante dos métodos e o efeito líquido no caminho crítico não foram isolados. Os três recortes em nível completo, dois deles na sacada em builds distintos, permitem estimar a ordem de grandeza. O nível 1 da sacada tem seu próprio A/B de RR1.

**Conclusão.** A parcela estimada fica abaixo de 3 ms mesmo antes de manter a aplicação de estado e cobrar reconhecimento, comparação e cópia. O piloto de estado puro está encerrado. O quadro do documento registra a avaliação de uma proposta. A ordem de desempenho segue com o planejador único em [plan.md](plan.md) e [performance-roadmap.md](performance-roadmap.md).

### 5.1 Métodos executáveis observados na mesma janela

| Método | Leitura no relatório 20 de `084040` | Efeito relevante |
| --- | --- | --- |
| `0x8e4` a `0x8e6` | 266.339 entradas/s no total, 160–211 ns cada, ~51 ms/s | Palavras de uniforme. `Maxwell3D::ProcessCBData` chama `ProcessCBMultiData` com uma palavra. A entrada multiword já usa a mesma rotina em lote. |
| `0x6c3` | 25.175/s × 684 ns, ~17 ms/s | Report. É um ponto de observação do estado e corta a corrida. |
| `0x3dd` | 1.545/s × 5.107 ns, ~7,9 ms/s | O offset em bytes é `0x0f74`, mapeado no emulador a `invalidate_texture_data_cache`. O handler chama `InvalidateGPUCache` e `WaitForIdle`. |

**Verificado no código.** No Vulkan, a invalidação passa pela GPU emulada. `RasterizerVulkan::WaitForIdle` notifica o cache de queries, pede saída do render pass, grava sincronização no command buffer e sinaliza ordenação ao gerenciador de fences. A temporização do método não separa esses custos nem mede a duração da barreira na placa. O cabeçalho qualifica o nome do registrador como inferido. [Mapa do Maxwell3D](../src/video_core/engines/maxwell_3d.h) · [Handlers do Maxwell3D](../src/video_core/engines/maxwell_3d.cpp) · [Backend Vulkan](../src/video_core/renderer_vulkan/vk_rasterizer.cpp)

**Hipótese distinta, sem item aberto.** Para uniformes, a pergunta seria quanto trabalho se elimina reunindo escritas escalares consecutivas no caminho multiword existente. É preciso preservar endereço, offset, limite de buffer, mapeamento por página, coerência e cada leitura ou efeito intermediário. Os ~51 ms/s incluem trabalho que o lote ainda faria. A contagem de macros elegíveis a execução na trás e o preparo por segmentos (PD-2) continuam nos respectivos planos.

### 5.2 Casos dirigidos que continuam úteis

Em qualquer desenho futuro que altere captura, agrupamento ou consumo de comandos, estes casos verificam a ordem observável e a vida dos dados. O caminho exato fornece os resultados de referência e cada efeito externo é emitido uma única vez.

| Caso | Falha que o teste deve revelar |
| --- | --- |
| Mesma forma com argumentos novos, colisão de hash, troca de modo de shadow, limite entre pacotes | Palavra antiga, continuação perdida ou estado frontal e traseiro divergente |
| Escrita repetida com report, query ou draw diferido intermediário | Efeito omitido, duplicado ou fora de ordem |
| Reescrita CPU/GPU e remap ABA no mesmo endereço, primeiro draw que escreve SSBO, imagem alias e cópia parcial | Comando ou leitura aceitos antes de o produtor tornar os bytes atuais visíveis |
| Anel cheio, consumidor atrasado, evicção e reutilização de slot, teardown durante trabalho pendente | Espera segurando recurso do produtor, uso após liberação, prefixo executado duas vezes |
| Consumidor de outro canal, fence tardio e mudança de geração entre preparo e emissão | Publicação adiantada ou reuso de recurso ainda em voo |
