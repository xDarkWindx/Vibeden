# Memória unificada: plano (UM)

Plano da mudança estrutural no caminho dos buffers: ligar a memória do jogo direto como buffer do Vulkan, sem cópia na
placa e sem rastreio de escrita por página. Nasce da direção do usuário (2026-11-15): os itens de desempenho podem
reescrever e desacoplar da arquitetura herdada do yuzu, com revisão em lote no fim. A ordem entre este e os outros
itens está em `plan.md`; as medidas que o motivam, em `draw-path-plan.md` 7.5. Estado: **rascunho do planejador de
desempenho**; ao codador só foi a sonda (UM-0).

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| UM-0 | sonda: a placa aceita importar a memória física do jogo como buffer? | `aberto`; ao codador depois do protótipo de MD | 4 |
| UM-1 | contagem: que parcela dos bindings é elegível, por jogo | `aberto`; espera UM-0 | 4 |
| UM-2 | primeira fatia atrás de política: leitura de vértice, índice e storage direto da memória do jogo | `aberto`; espera UM-1 | 4 |
| UM-3 | escrita da GPU direto na memória do jogo, leitura da CPU sem download, fence exato | `aberto`; espera UM-2 | 4 |
| UM-4 | retirar o rastreio de página e o cache do que saiu dele | `aberto`; espera UM-3 | 4 |

## 1. Por quê (medido; fontes em `draw-path-plan.md` 7.5 e 11, e `findings.md`)

O console tem memória unificada: a GPU lê e escreve a RAM do jogo. Aqui, por herança, o cache de buffers mantém uma
cópia de cada faixa na placa, descobre escritas da CPU por proteção de página e traz de volta por download o que a
GPU escreveu. O que isso custa hoje:

- **Threads do jogo:** 146 mil travas por segundo e 751 ms/s de espera em `OnCPUWrite` no FE; ~1.000 páginas por
  quadro voltam a ser protegidas e a disparar na primeira escrita.
- **Trás:** uniformes, sincronização de buffers, lotes de invalidação e uploads inline somam ~23% da thread no
  Ocarina e ~20% no FE (perfis sem estatísticas), com troca de proteção de página na própria trás.
- **Idas e voltas de GPU:** no Ocarina a frente espera fences 102 ms/s para receber 12,6 MB/s de downloads de buffer
  que o jogo lê (o brilho da tela, `speed-round.md` V1.5).
- **Complexidade que só existe por causa da cópia:** escritas seguradas e o grão de 4 B, janelas de 8 MiB dos bindings
  nativos, command lists escritas pela GPU, o item E2a.

## 2. Ideia

- A memória física emulada é um mapeamento só do processo (`Common::HostMemory`, o *backing*). Importa-se esse
  backing como `VkBuffer`, em blocos e sob demanda, por `VK_EXT_external_memory_host` (as duas placas do usuário têm a
  extensão, com alinhamento de 4 KiB: `reference/host-rtx5060ti-610.88`, `reference/host-rx9070xt-2.0.416`).
- Um binding vira (buffer do bloco, offset): conta de endereço, sem consulta a cache, sem upload, sem página
  protegida. O que a GPU escreve cai direto na RAM do jogo, na ordem em que a placa executa; a CPU lê sem download.
- **Continua como hoje:** texturas (formato e layout diferentes); uniforme escrito por comando, que precisa do
  instantâneo por draw (3, H3); tudo o que a placa ou o alinhamento não aceitarem, pelo caminho de cópia atual.
- Importa-se o backing **físico**: mapear e desmapear memória do jogo não mexe nele.
- **Forma (princípios de `draw-path-plan.md` 3.4):** os blocos importados ficam numa tabela contígua de tamanho fixo e são
  referidos por índice e geração, nunca por ponteiro guardado; o núcleo decide elegibilidade com faixas e índices, sem
  tipo do Vulkan, e é testado sem backend; o import, os buffers e a aposentadoria ficam no adaptador; toda queda para
  o caminho de cópia é contada por motivo.

## 3. O que precisa ser verdade (hipóteses, cada uma com o teste que a decide)

| # | Hipótese | Como se testa |
| --- | --- | --- |
| H1 | a placa importa uma vista de seção mapeada (`CreateFileMapping2`, `MapViewOfFile3`) como memória de host | UM-0, nas duas máquinas |
| H2 | ler vértices, índices e storage da memória do host custa menos do que copiar e rastrear | UM-2: A/B por política no FE e no Ocarina; o risco é geometria grande lida pela placa a cada quadro |
| H3 | ordem dos comandos: página escrita por comando (`cb_data`, upload inline, cópia DMA) não pode ser lida sem cópia por draw já gravado | a página fica "escrita por comando" e os bindings sobre ela usam a cópia de hoje; UM-1 conta quantas são |
| H4 | o jogo só reescreve ou lê uma faixa depois do fence dela, e o fence espera a GPU do host | UM-3 mede o custo do fence exato; hoje `native_acquire_fences=force` já espera no acquire nativo |
| H5 | alinhamento de offset: storage pede base alinhada | base alinhada e offset no shader, como o binding de ponteiro nativo já faz; uniforme fica na cópia |
| H6 | textura e buffer sobre a mesma memória | a regra de flush entre caches continua; página com imagem escrita pela GPU fica fora |
| H7 | faixa contígua no endereço da GPU é contígua no físico | já medido nos bindings nativos (`several physical ranges` 0/s); o que não for usa a cópia |

Nenhuma hipótese relaxa comando: o que não se prova elegível continua no caminho exato de hoje.

## 4. Etapas e portões

- **UM-0, sonda (só diagnóstico; política experimental `guest_memory_import = off | probe`, padrão `off`).** Com
  `probe`, na criação do dispositivo: lê `minImportedHostPointerAlignment`, pede os tipos de memória de um bloco do
  backing (`vkGetMemoryHostPointerPropertiesEXT`), importa-o, cria um buffer com os usos de vértice, índice, uniforme,
  storage e transferência, liga, e desfaz tudo. Uma linha de log com cada passo e o código de erro do que falhar.
  Nada é usado para desenhar. **Portão:** import aceito na RTX; na RX 9070 XT quando o usuário puder.
- **UM-1, contagem (estatística).** Por binding de vértice, índice e storage: contíguo no físico, dentro de um bloco,
  página escrita por comando, página com imagem. Sai a parcela elegível por jogo. **Portão:** maioria elegível em
  pelo menos dois jogos.
- **UM-2, primeira fatia (política, padrão desligado).** Bindings só de leitura elegíveis ligados do bloco importado;
  o resto como hoje. Com conferência: no bind, compara a cópia do cache com a memória do jogo e conta diferença.
  **Portão:** imagem igual nos quatro jogos e tempo de quadro melhor no FE ou no Ocarina.
- **UM-3.** Storage escrito por compute direto na memória do jogo; leituras da CPU e da frente esperam a placa em
  vez de baixar; fence exato. **Portão:** o brilho do Ocarina estável sem download, sem custo acima do orçamento.
- **UM-4.** As páginas que saíram do cache deixam de ser protegidas: E2 some para elas; o cache encolhe.

## 5. O que derrubaria

- A placa recusar o import do backing (H1), ou aceitar só com usos que não servem.
- Leitura de geometria da memória do host custar mais do que a cópia (H2): aí só as páginas reescritas todo quadro
  ficam na memória do host e a geometria estática continua espelhada na placa.
- Defeito visual por reuso de memória antes de a placa ler (H4) sem que o fence exato resolva dentro do orçamento.

## 6. Relação com os outros itens

E2a, MD e DT (`draw-path-plan.md` 11, 14 e 12) são independentes e continuam: E2a perde alvo à medida que páginas
saem do rastreio, MD continua valendo (a frente segue lendo memória em macros), DT trata texturas. O item "uniforme
por comando" de `draw-path-plan.md` 7.5 fica para depois de UM-2, porque boa parte do custo dele é o rastreio.
