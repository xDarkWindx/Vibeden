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

