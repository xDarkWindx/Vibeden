# Recompilação de blocos de comandos da GPU

| Item | Estado | Decisão pendente |
| --- | --- | --- |
| Blocos de comandos | `em desenho` · planejador · classe contrato · base `1fcfc7d` | Revisar a fronteira de observação e a prova de equivalência. A primeira entrega proposta mede a recorrência de uma família. |

**Objetivo.** Reduzir o tempo entre dois quadros apresentados compilando uma sequência recorrente de métodos para um pequeno programa interno. Cada execução recebe os argumentos daquela ocorrência. O primeiro ganho procurado é eliminar interpretação, empacotamento e despacho repetidos. Uma segunda oportunidade é manter trabalho pronto enquanto outro trecho aguarda um resultado. A ordem observável continua sendo a do processador de comandos.

**Evidência.** Na sacada do Ocarina, a janela de 80 a 100 s da partida `065841` teve 433 quadros, 46,1 ms de média, 3.005 draws por quadro e 13,9 ms de trás ociosa. O perfil `132327` atribuiu 54,9% das amostras da frente a `Drain`. São builds e instrumentos diferentes. A simulação DP0 encontrou recorrência de partes do estado e poucos acertos para o draw inteiro. **Hipótese por testar:** uma parcela cara do fluxo contém a mesma sequência de métodos mesmo quando seus argumentos mudam. Os resultados de DP0 não medem essa recorrência. [Rodada da sacada](logs/2026-11-17-auto-c3a-c2502df/) · [Perfil](logs/2026-11-15-perfis-dbbc07c/) · [DP0, seção 7.3](history/draw-path-plan-record.md)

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

As regras e os dados do programa pertencem a um núcleo puro. O caso de uso decide formar, reconhecer, validar e executar um bloco. Os adaptadores conhecem a engine, o anel, os caches ou Vulkan. A composição liga política e diagnóstico. No núcleo cabem valores, vetores contíguos e motivos de recusa. Os tipos do backend e os locks ficam com seus donos. [Camadas, dados e propriedade](draw-path-plan.md#31-camadas-concêntricas-e-direção-das-dependências) · [Contratos de memória, ordem e apresentação](architecture-plan.md#22-contratos)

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

**Dependências entre produtores e consumidores.** Reaproveitar a declaração de efeitos ED e o levantamento do Lichii na seção 0 do roteiro. Para macro de estado elegível, o plano vigente conta primeiro a cobertura de `AnalyzeEffects`. Executá-la em ordem na trás e aguardar seu resultado na primeira leitura dependente é um caminho próprio, inclusive se o bytecode for encerrado. Para outros produtores, a declaração acompanha a publicação do trabalho e identifica espaço, faixa física conhecida ou escrita indeterminada, posição e condição de visibilidade. Cobrir alias, remap, sobreposição parcial e todas as escritas anteriores relevantes. A primeira escrita de um draw precisa estar representada antes de a frente decidir. Faixa de imagem ou escritor indeterminado exige encaminhamento ao dono. Onde o caminho atual carece de prova de visibilidade da imagem, excluir o caso da aceleração e manter MD-B1 aberto. A concordância entre dois leitores com a mesma lacuna não prova correção. [Levantamento e ordem de MD](performance-roadmap.md) · [Primeira escrita, imagens e MD-B1](draw-path-plan.md#282-parecer-dos-deltas-de-md-b1-e-c3-b1-sobre-32264541-revisor-2026-11-17)

Passar pela posição do anel prova consumo na CPU do host. Quando a placa produz os bytes, também são necessários o tick da transferência, a cobertura de bytes e a validade até a leitura. O dono da coerência publica a conclusão. A frente só usa resultados publicados. Ao aguardar, solta os recursos necessários ao produtor e estaciona apenas o canal dependente quando o protocolo permitir. Uma decisão de fluxo ou uma leitura do guest encerra o avanço especulativo. Escritas concorrentes da CPU exigem captura sincronizada ou caminho exato. Comparar gerações após um acesso concorrente não torna esse acesso seguro. Preservar W1 e P0, o corte das listas, os fences de apresentação e o padrão de promoção de MD enquanto MD-B1 estiver aberto. [Consumidor de listas](gpu-produced-data-plan.md) · [Princípios do projeto](../AGENTS.md)

**Segmentos de draws (PD-2).** Só abrir a etapa se, depois da primeira mudança medida, o preparo ainda dominar o quadro. A trás resolve o estado e fecha um segmento no primeiro efeito não representado, query, dependência de leitura após escrita, troca de render pass ou limite. Um worker começa preparando descritores em memória privada a partir de uma foto imutável, com handles geracionais retidos. A trás junta resultados por número de sequência e continua dona das barreiras, queries, caches mutáveis e submissão. Revalidar recursos antes do primeiro efeito. Na falta, reconstruir o segmento pelo caminho usual. Se um recurso de GPU já foi submetido, sua retenção vai até o fence do uso. Limitar a fila e executar em série sob pressão. Cancelamento de canal invalida a sessão, esvazia trabalho pendente e libera recursos em voo no marco correto. Gravação Vulkan paralela é uma extensão posterior com pools por thread e contrato próprio. [Pacotes, segmentação e limites de PD](draw-path-plan.md#241-o-que-os-recomps-do-mesmo-jogo-fazem-levantamento-de-leitura-2026-11-16-longshot-01d3ee79-nx2navi-52569592-relato-de-subagente-não-conferido-por-mim)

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

**O que aproveitamos.** A tabela ED alimenta os limites de bloco e as dependências. O bytecode avalia ST-1 em uma família observada. DP0 fornece o controle para distinguir reuso de estado e de sequência. PD-2 consome a fronteira de pacotes quando a medida justificar. LW-2 continua candidato para cópias no produtor. Cache de descritores do FE, memória unificada e compilação nativa do bytecode ficam fora do piloto para que um ganho tenha uma causa identificável. A primeira decisão do revisor é se as condições de corte preservam todos os observadores de posição e de estado. [Plano do draw](draw-path-plan.md) · [Método de medição](measurement.md) · [Orçamento e candidatos](perf-ledger.md)
