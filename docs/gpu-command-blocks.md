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
