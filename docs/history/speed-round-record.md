# Registro de `speed-round.md`

Seções movidas de `docs/speed-round.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/speed-round.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### V8.1 Leitura do perfil e do log da mesma partida (planejador, 2026-11-14; partida `112545`, `dev` `3e19b3fb`, Ocarina parado na sacada; `docs/logs/2026-11-14-speed-cf460d1/`, o perfil e o log; uma captura de 32,6 s, PDB casado)

Grau: **medido, uma captura**. O perfil só vê CPU em uso; espera bloqueada não aparece. Com o perfilador ligado a
partida deu 18,4 FPS, 2.315 draws por quadro.

- **Quem ocupa núcleo:** `CPUCore_0` 94% de um núcleo; `GPUBack` (a trás) 83%; `CPUCore_4` e `CPUCore_5` 78% e 74%;
  `GPU` (a frente) 49%; `VulkanWorker` 20%.
- **A frente e a trás quase não andam juntas.** 59% do tempo de CPU da frente é `GpuSplit::Drain` (ela gira esperando a
  trás). No log: a frente espera a trás 70% de cada segundo, em **16.720 drenos por segundo de `macro memory`
  (354 ms/s)** e **2.190 de `semaphore acquire` (321 ms/s)**; a trás fica ociosa 18,6% do tempo em 50.800 intervalos
  de 3,7 µs por segundo, que são as trocas de mão. O teto de ganho de tirar as esperas é a ociosidade da trás: de
  ~51 ms para ~42 ms por quadro (**hipótese de teto, ~20%**).
- **Dos acquires que drenam, metade não precisava:** `before the drain: ready 1136/s, word changed by the drain
  980/s`. Em 1.136 de 2.190 por segundo a palavra do semáforo já estava satisfeita antes do dreno.
- **A trás, por dentro (percentual do tempo de CPU da thread):** `RasterizerVulkan::Draw` 41,7% (espalhado:
  `ConfigureImpl` ~33% entre buffers, storage, views; nenhum item acima de 4%); compute 16,0% (o binding de storage de
  compute passou de 2,4% para 5,6% desde o perfil `084755`); clear 7,5%, quase todo em recriar alvo
  (`FindRenderTargetView` → `JoinImages` → apagar, criar e enviar imagem; era 1,6% na saída da cabana); upload inline
  5,6%. `GpuSplit::BackLoopImpl` tem 13,6% de tempo próprio: **é o giro de espera da trás, não custo por entrada do
  anel** (`perf-ledger.md` 8.3, verificado lá no log e no código; a primeira versão deste parágrafo dizia o contrário,
  **retirado**).
- **Um ponto quente localizado:** `MemoryManager::DeviceContiguousSize` 5,8% de tempo próprio da trás, mais a parte de
  `GpuToCpuAddress` que ele chama (58% de 4,1%): **~8% da thread de trás**, 99,65% chamado de
  `BufferCache::ComputeNativeStorageBinding` (o binding de storage nativo, 7.9).
- **Escritas de registrador repetidas** (linha D3 do log): das 1,72 milhão por segundo vindas de macros, 579 mil
  repetem o valor que o registrador já tem (34%); das 609 mil diretas, 160 mil (26%). Um só método, `0x586`, soma 292
  mil por segundo.
- **A thread principal do jogo:** em `CPUCore_0`, 64% é código do jogo (JIT), ~15% é leitura de relógio
  (`WallClock::GetCNTPCT`) e ~10% é leitura pelo caminho lento de página em cache da GPU. `perf-ledger.md` (seção 2,
  "Parado na saída da cabana", item 1, e 9.1) já olhou os dois: o relógio é um `rdtsc` com multiplicação e o custo é o
  jogo consultando; a frente nunca espera o jogo, então isso não limita o quadro hoje. **Retirado** o "parte disso é
  nossa" da primeira versão. O que mudou em quatro dias, nos cinco perfis guardados: o relógio foi de 4,3% para 10,7%
  desse núcleo (sem explicação; o jogo consulta mais com o quadro mais longo é hipótese).
- **Os cinco perfis guardados (2026-11-11 a 2026-11-14) dão a mesma forma:** giro da trás 14 a 17,5%, `Drain` 54 a 59%
  do tempo da frente, draw 37 a 42%, compute 12 a 17%. O que cresceu: `DeviceContiguousSize` (3,1 a 4,4% → 7,9%) e o
  clear nesta vista.


<!-- moved from docs/speed-round.md -->

### V10.5 Como motores e emuladores velozes tratam o mesmo problema (planejador, 2026-11-14, a pedido do usuário; pesquisa na web, seis buscas; grau: leitura de documentação e de relatos de quem fez, nada medido aqui)

- **Comando de draw guardado, invalidado por dependência (Unreal, desde a 4.22).** O comando de draw de malha estática
  é montado quando o objeto entra na cena e reaproveitado todo quadro; "todo dado lido ao montar é dependência do
  comando guardado; quando muda, o comando é invalidado". O que muda por quadro vai por buffers uniformes da cena,
  atualizados antes do draw, e não por comando refeito. O quadro vira uma travessia de comandos visíveis.
  (https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)
- **Renderizador sem estado, pacotes de draw e chave de ordenação (Molecular Matters, Stingray/Bitsquid, bgfx).** O
  draw é um pacote com tudo o que precisa (estado, recursos, geometria) mais uma chave; nada depende de estado
  global deixado pelo draw anterior. Dá reprodutibilidade e deixa trocar o backend ou a ordem sem tocar em quem emite.
  (https://bitsquid.blogspot.com/2017/02/stingray-renderer-walkthrough-3-render.html)
- **Dado por draw sem descritor novo (Granite, Wicked Engine, proposta do `VK_EXT_descriptor_buffer`).** Para o que
  muda a cada draw, a recomendação é push constants ou endereço de buffer em push constant; texturas por índice num
  conjunto bindless ligado uma vez. Push descriptors saem tão rápidos quanto descriptor buffer na NVIDIA, com código
  mais simples. (https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_descriptor_buffer.html;
  https://themaister.net/blog/2019/04/20/a-tour-of-granites-vulkan-backend-part-3/;
  https://wickedengine.net/2021/04/bindless-descriptors)
- **Emuladores: rastreio de escrita por região com alça por consumidor (Ryujinx) e espelho de memória por proteção de
  página (shadPS4).** No Ryujinx cada buffer ou textura segura uma alça de região com a sua própria marca de sujo e um
  número de sequência que evita reconferir no mesmo draw; uma mudança posterior fez a conferência de sujo da textura
  **não consumir** a marca. No shadPS4: a consulta de sujo tem de ser barata porque acontece várias vezes por draw, e
  há caminho especial para uniform pequeno em página que a GPU não escreveu. São o "sinal que falta" de V10.2, feito
  de duas formas. (https://git.dawidpotocki.com/mirror/ryujinx/plain/Ryujinx.Memory/Tracking/RegionHandle.cs?h=1.1.352;
  https://shadps4.net/?p=180)

**O que isso sugere para o nosso desenho (hipótese de direção, não decisão):** (1) o draw persistente com lista de
dependências explícita é o padrão dos motores, e casa com "idempotente" e com "maleável": uma regra nova é uma
dependência nova; (2) o sinal de escrita deve ser **por consumidor e não consumível** (uma alça ou carimbo que cada
memo compara, em vez de um bit global que o primeiro leitor apaga); (3) uniform pequeno por push constant ou por
endereço de buffer evitaria a cópia por draw, mas muda o shader gerado: é a parte mais cara de adotar; (4) nada disso
dispensa a medida de V10.3: num emulador quem decide o draw é o jogo, e a taxa de repetição é do jogo, não nossa.

