# Registro de `unified-memory-plan.md`

Seções movidas de `docs/unified-memory-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/unified-memory-plan.md -->

### 4.1 Relato: UM-0, a sonda (codador, 2026-11-15; `deb417a6..3c988026`)

```text
Item: UM-0. Commits: `deb417a6..3c988026` (5 commits). Relato: `unified-memory-plan.md` 4.1.
Harnesses: policy-harness: 77 casos puros / 1.144 asserções (era 73; +1 da política, +3 do decisor), -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, mais 2 processos isolados (e2e e captura); 79 casos isolados nas mutações.
Mutações: 15 de 15 derrubadas por asserção (5 do registro, 10 do decisor; `gmi-default-probe` derruba 21, as outras 1 cada); controles 0 de 79, 10 de 10 do executor classificados.
msvc-check: msvc-check: 14 file(s): 12 checked, 0 partial, 2 not checked, 0 failed; 0 finding(s); 2 non-C++ file(s) out of scope; 0 informational C4244 line(s).
Não compilou na nuvem: `guest_memory_import_probe.cpp`, `vulkan_wrapper.cpp` (not checked: falta `vulkan/vk_enum_string_helper.h`); `vulkan_device.cpp`, `renderer_vulkan.cpp`, `video_core.cpp` só pelo msvc-check; nenhum linka. Com um stub local desse cabeçalho (cópia de `MSVC_CHECK_OUT`, fora do repositório): 14 checked, 0 findings.
Só o Windows confirma: o import aceito pela placa (H1); `Scheduler::Finish` nessa altura da partida; a leitura da GPU igual à da CPU; o custo do import de 1 GiB (as linhas trazem o tempo em us).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado. Com `off`: uma leitura de `Policy::Session()` na criação do dispositivo e outra em `CreateRenderer`, uma vez por partida.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- Com `off` nada novo é habilitado, criado ou logado, salvo a entrada `guest_memory_import=off (origin: default; ...)` na linha `[Policy] effective`, que o registro imprime para toda política.
- Onde roda: `VideoCore::CreateRenderer` (`video_core.cpp`), logo depois de `RendererVulkan` pronto e antes de `BindRenderer`, chamando `RendererVulkan::ProbeGuestMemoryImport`. Não no fim do construtor porque o `Core::DeviceMemory` (base e tamanho do backing) só é alcançável a partir de `Core::System`; o gerenciador que o renderizador recebe guarda a base privada e não tem o tamanho. Custo: `Common::HostMemory::BackingSize()` (acessor novo, `common/host_memory.h`).
- (c) está dentro: `Scheduler::Record` + `Finish` bastam, sem reestruturar a inicialização. O destino da cópia vem do `MemoryAllocator` (`Download`), é preenchido com `0xA5` antes, e a janela de 4 KiB é a primeira página não zerada do bloco de 2 MiB (desvio do pedido, que dizia offset 0: um backing recém-criado é só zeros e "igual" seria trivial; sem página com dados usa o offset 0 e diz `matches_all_zero`). A CPU lê a janela antes e depois; se mudou, o resultado é `inconclusive`.
- `HOST_MAPPED_FOREIGN_MEMORY` só é tentado se o bloco de 2 MiB com `HOST_ALLOCATION` falhou.
- A extensão ausente é dita uma vez, pela sonda; `vulkan_device.cpp` não loga nada. Superfície: a linha antiga `Device doesn't support extension VK_EXT_external_memory_host` (lista de recomendadas, `vulkan_device.cpp`) já saía sempre antes, porque a extensão não está em `FOR_EACH_VK_EXTENSION` e nunca foi carregada; com `probe` e extensão oferecida ela passa a sair carregada e a linha some.
- Destruição: `ImportedBlock` (buffer, depois memória) por bloco, antes do próximo tamanho; o buffer de destino do (c) morre dentro de `ReadBack`, depois do `Finish`.
- `code-index.md` estava 14 bytes abaixo do teto: encurtei a prosa das linhas de `macro_read_*`, `front_sim_note`, `gpu_wait_origins`, da linha `frame-stats-harness` e do `policy-harness` para caber as 4 linhas novas (16 bytes de folga).

**Linhas de log** (todas com o prefixo `[GuestMemoryImport] `, nível info salvo as três últimas, erro). `<rótulo>` é `HOST_ALLOCATION <N MiB|GiB>` ou `HOST_MAPPED_FOREIGN_MEMORY <N MiB|GiB>`.

| Linha | Se aparecer, significa |
| --- | --- |
| `VK_EXT_external_memory_host is not offered by the device; the probe stops here` | a placa/driver não oferece a extensão: H1 cai neste dispositivo |
| `the emulated physical memory has no backing; the probe stops here` | defeito de montagem (base nula ou tamanho 0), não do driver |
| `VK_EXT_external_memory_host enabled; minImportedHostPointerAlignment=<A>; backing base=<0x..> (aligned to <N>), size=<S>` | passo (a); base alinhada a menos que `A` aparece como "not tried" |
| `<rótulo>: skipped, larger than the backing` | bloco maior que o backing, não tentado |
| `<rótulo>: not tried, the pointer <0x..> or the size is not a multiple of the alignment <A>` | o backing não serve ao import como está (base ou tamanho desalinhados): o desenho teria de alinhar |
| `<rótulo>: vkGetMemoryHostPointerPropertiesEXT failed: <VkResult>` | o driver recusa esse ponteiro para esse tipo de handle (na Windows, é aqui que uma vista de seção mapeada falharia) |
| `<rótulo>: vkGetMemoryHostPointerPropertiesEXT memoryTypeBits=<0x..>` | tipos de memória que aceitam o ponteiro |
| `<rótulo>:   allowed type <i> flags=<0x..> heap=<h> heap_flags=<0x..>` | uma linha por tipo permitido (flags de propriedade e heap) |
| `<rótulo>: vkCreateBuffer failed: <VkResult>` | o driver recusa o buffer externo com esses usos ou esse tamanho |
| `<rótulo>: buffer requirements size=<n> alignment=<n> memoryTypeBits=<0x..>` | requisitos do buffer |
| `<rótulo>: no memory type is allowed by both the buffer (<0x..>) and the pointer (<0x..>)` | interseção vazia: não há onde importar |
| `<rótulo>: the buffer requires <n> bytes, the block is <n>` | requisito acima do bloco; o import é tentado assim mesmo e deve falhar na linha seguinte |
| `<rótulo>: vkAllocateMemory (import) into type <i> failed: <VkResult>` | o driver recusou o import em si (o passo que decide H1) |
| `<rótulo>: vkBindBufferMemory failed: <VkResult>` | importou, mas não liga ao buffer |
| `<rótulo>: imported and bound as a VkBuffer (memory type <i>, flags=<0x..>)` | sucesso do passo (b) para esse bloco |
| `<rótulo>: ok in <t> us` ou `<rótulo>: failed in <t> us` | resultado e tempo do bloco (de GetMemoryHostPointerProperties até a ligação, sem a destruição) |
| `read check: the target buffer is not host visible; check skipped` | o alocador não deu um destino legível pela CPU; (c) não rodou |
| `read check: the memory changed while the GPU read it (offset <0x..>); inconclusive` | a CPU viu a janela mudar entre as duas leituras; repetir |
| `read check: GPU read matches (4096 bytes at block offset <0x..>, <n> of them non-zero)` | a GPU leu os bytes do jogo pelo buffer importado |
| `read check: GPU read differs at byte <n> of the window at block offset <0x..> (CPU <0x..>, GPU <0x..>)` | o import foi aceito mas a GPU não vê o mesmo conteúdo: o import não serve |
| `summary: extension=yes alignment=<A> largest_host_allocation=<N MiB\|GiB\|none> largest_mapped_foreign=<...\|none> gpu_read=<not_run\|inconclusive\|matches\|matches_all_zero\|differs_at_<n>>` | resumo; `not_run` é (c) sem rodar porque o 2 MiB não foi importado |
| (erro) `the probe stopped by a Vulkan error: <what>` / `by an exception: <what>` / `by an unknown exception` | a sonda abortou no meio, sem o resumo; a partida segue |

