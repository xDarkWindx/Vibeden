# Arquitetura do Vibeden

Único documento de princípios e do desenho atual do emulador. Atualize no lugar quando uma mudança estrutural mudar
contratos, threads ou donos de estado (não acrescente histórico por rodada).

---

## 1. Princípios de arquitetura (direção, não trava)

No choque com compatibilidade ou desempenho real, vale a ordem de `AGENTS.md` 1 (**imagem certa > velocidade >
exatidão > forma**). Num emulador o quadro é do jogo: ordem dos comandos, tempo e aliases vêm do guest, então técnica
de engine só entra na forma adaptada abaixo. Os princípios valem para código novo ou tocado; reescrever o herdado
para cumpri-los é fundação (`AGENTS.md` 4.2), com teto medido antes.

- **Regras práticas do núcleo:**
  1. **Zero `if` por jogo:** toda descoberta vira regra geral do hardware no contrato responsável, com teste que roda
     sem o jogo (harness, programa em `docs/dumps/`; quando precisa do jogo ao vivo, roteiro em
     `tools/debug-server/routes/`). Casar por identidade (hash de macro ou de programa) só como substituto equivalente
     ao caminho geral, que segue existindo como queda (`HLE_MACRO_ELEM` e `Fallback` em `video_core/macro.cpp`); nunca
     para mudar o resultado de um título.
  2. **Paga quem usa:** caminho caro atrás de teste barato, sempre medido.
  3. **Uma fonte de verdade por fato, com dono:** os caches (thread de trás) são donos do conteúdo e das faixas exatas;
     outras threads consomem o que eles publicam, sem consultar os caches diretamente.
  4. **Políticas como dados:** escolhas duradouras vivem em `src/core/policy_registry.h` (`EDEN_POLICY`), com modo
     exato selecionável, log `[Policy] effective` e contador.
  5. **Falha fechada e visível:** instrução/estado não suportado vira recusa contada ou erro logado, nunca lixo
     silencioso.
  6. **Defender no ponto de consumo:** dados vindos de produtores que podem falhar ou atrasar são validados antes de
     alterar estado compartilhado. Resultado guardado só vale se o que ele leu não mudou (conteúdo ou geração,
     protocolo do leitor em `video_core/map_generation.h`); notificação que pode faltar não é prova.
  7. **Concorrência sem degradar a trás:** todo pacote de desempenho declara travas novas, esperas novas e trabalho que
     entra na trás; estrutura lida por outra thread prefere escritor único + leitura sem trava (*wait-free*/pré-filtro).
     Espera nova nomeia o que espera (posição do anel, fence, publicação); o `DrainBack` completo de 2 é exceção
     herdada, não modelo.
  8. **Cache ou produtor, declarado:** objeto do host é cache do guest (some e é refeito sem mudar a imagem) ou é o
     produtor dos bytes (escrito pela GPU, o guest ainda não os tem). Produtor só é descartado com caminho de
     devolução, ou sob mitigação declarada com alarme (`contained_images=discard`, `[ContainedImages]`).
  9. **Um fato, um número:** não fundir num contador de "versão" fatos com dono e ritmo diferentes (tabela em 2).
  10. **Decidir sem efeito, preparar idempotente:** para código que fica (experimentos seguem `AGENTS.md` 4.1), decisão
      nova (acerto/falta, postar/emprestar) é função pura de valores, devolve motivo (como `LendReason`) e mora em
      header sem Vulkan, trava, `getenv` ou log, testado em harness na nuvem; preparar/sincronizar estado é "garanta
      que está em dia", não evento entregue uma única vez (emissão de draw, query ou marcação de escrita não se repete).
- **Técnica de engine, na forma que serve a um emulador:**
  - *Dados:* contíguos nas tabelas quentes e arena por quadro onde medido; sem ECS.
  - *Referências:* o que cruza thread ou sobrevive ao tick vai como valor (índice + geração ou tick) ou cópia no
    pacote (`render_thread.h`), nunca ponteiro para estado mutável da dona. `Common::SlotId` é índice sem geração: só
    vale dentro da thread dona do cache.
  - *Dependências:* cada operação declara o que lê e escreve para emitir a barreira mínima e não encerrar render pass
    à toa (`video_core/feedback_barrier.h`); a ordem é a do guest, sem render graph que reordene.
  - *Backend:* sem RHI enquanto o Vulkan for o único backend de desempenho; o corte é regra neutra ↔ adaptador `vk_*`.
  - *Não se aplicam:* fixed timestep (o tempo é do guest) e hot-reload de sistemas.

---

## 2. Os três contratos centrais e invariantes de núcleo

| Contrato | Pergunta que responde | Dono principal |
| --- | --- | --- |
| **Memória** | Quem produziu estes bytes, qual versão o consumidor precisa e até quando vale? | Thread de trás (`BufferCache`, `TextureCache`, `QueryCache`) |
| **Sincronização** | Qual condição precisa ser satisfeita, quem satisfaz e como esperar sem bloquear o produtor? | Frente (`puller.cpp`, `dma_pusher.cpp`) + `FenceManager` / `SyncpointManager` |
| **Apresentação** | Quando a imagem está pronta, exibível e seus recursos podem ser reutilizados? | Serviços de vídeo (`vi2`, decodificador nativo) + thread de trás |

**Fatos que não se fundem** (regra 9; desenho de contrato diz quais toca e quem é o dono de cada um):

| Fato | Onde vive hoje |
| --- | --- |
| Versão dos bytes (CPU ou GPU escreveu por último) | `GPUDirtyMemoryManager`, `buffer_cache/word_manager.h` (`Type`), `buffer_cache/buffer_write_states.h` |
| Identidade do mapeamento GPU → dispositivo | `MapGeneration` (`video_core/map_generation.h`) |
| Geração de view/descritor (view, banco, slot ou payload mudou) | `TextureCache::view_generation`/`bank_generation` (`texture_cache/texture_cache_base.h`), `ConfirmedGpuImages` (`slot_generation`), `UpdateDescriptorQueue::Generation` (`renderer_vulkan/vk_update_descriptor.h`); bytes TIC/TSC em `DescriptorTable` (`texture_cache/descriptor_table.h`) |
| Trabalho processado (posição no anel) | `GpuSplit` (`write_position`, `consumed`; `video_core/gpu_split.h`) |
| Dependência satisfeita (acquire × release) | `ReleaseNotes` (`engines/acquire_answer.h`), `GpuSplit::NoteQueuedRelease` |
| Conclusão física na GPU | `FenceManager`, tick de `vk_master_semaphore.h` |
| Publicação para outra thread | `query_cache/query_publication.h`, `DiscardWatch::Publish` |
| Vida do objeto na GPU | `DelayedDestructionRing`, `vk_resource_pool.h` |
| Descarte / invalidação com motivo (e visibilidade host separada) | `DiscardedRanges` (`texture_cache/discarded_ranges.h`), `SupersededTarget::Reason` (`texture_cache/superseded_target.h`); visibilidade CPU/VMA em downloads é outro fato (`InvalidateDescriptor` em `video_core/staging_invalidate.h`) |

**Invariantes de núcleo (não quebrar):**
- `GPUDirtyMemoryManager` (`src/core/gpu_dirty_memory_manager.h`): preservar **W1** (um escritor por gerenciador) e
  **P0** (um `Gather` por vez por gerenciador, aplicando na ordem das retiradas).
- **Split frente/trás:** a frente não consulta caches nem o scheduler, nem após espera parcial. Única exceção: depois
  de um `DrainBack` completo, a frente pode usar o rasterizador até enfileirar novo trabalho (`puller.cpp`,
  `ProcessSemaphoreAcquire`).
- **Ciclo de vida por sessão:** `SessionLifecycle::Reset` (`src/video_core/session_lifecycle.h`) limpa todo estado
  por página/estatística na abertura de uma nova partida no mesmo processo.

---

## 3. Como o emulador é desenhado hoje (mapa do código)

### 3.1 Pipeline multi-thread da GPU (Vulkan)

```text
[Threads do jogo (CPU/JIT)]
       │ GPFIFO / escritas CPU / leituras CPU (armadilhas fastmem)
       ▼
[GPU — Frente]           puller.cpp, dma_pusher.cpp (EDEN_GPU_SPLIT=2)
  • Consome GPFIFO, roda macros na frente e grava o anel da trás.
  • Evita drenos via: acquire_answer=noted, acquire_equal=latched,
    macro_memory_reads=snapshot, gpu_written_lists=indirect (SL-5 / cut).
       │ ring de métodos/comandos
       ▼
[GPUBack — Trás (E)]     vk_rasterizer.cpp, caches, render_view.h
  • Dona de BufferCache, TextureCache, QueryCache e PipelineCache.
  • Prepara metade de buffers/estado e decide o que postar vs. emprestar.
    Padrões: uniform_keep_reuse=pool, exact_query_flush=on,
    payload_query_on_engine=fence, coalesced_signal_wait=none,
    handle_table_read=staged, e2_samples_budget=e2-2 (com uniform-align),
    posted_blit=on, posted_buffer_ops=on, posted_fence=on,
    wfi_guest_sync=carry, native_acquire_fences=idle,
    inline_upload_defer=caches, feedback_barrier=written, color_feedback=written.
       │ pacotes em anel SPSC (render_thread.h)
       ▼
[GPURender — Render (R)] render_thread.h (render_thread=on, só Vulkan)
  • Consome pacotes postados por E (draws simples, tabelas de handle, clears,
    blits, buffer ops, reports de amostras, WFI guest sync; opt-in:
    posted_dispatch=on, posted_fence=post) e grava comandos Vulkan em paralelo.
  • Casos fora do conjunto elegível usam LendDraw (E estaciona, R executa).
  • OpenGL ignora a chave e roda tudo na thread que prepara.
       │ command buffers / fences
       ▼
[Vulkan Worker + Fence Thread]  fence_manager.h, vk_scheduler.cpp
  • Submete batches (EDEN_FLUSH_DRAWS=128 no Switch 2) e processa fences/downloads.
  • Fixação de núcleos no Windows: gpu_thread_placement=pin (gpu_thread_placement.h).
```

### 3.2 Memória, coerência e `PageLedger`

- **`PageLedger` (`src/video_core/page_ledger.h`):** dono único por sessão das estruturas por página de 4 KiB
  (inicializado em `SessionLifecycle::Reset`):
  - páginas quietas (`quiet_pages.h`, `QuietOwner`),
  - páginas escritas pela GPU (`gpu_written_pages.h`, `gpu_written_registry.h`),
  - espelho sem trava de escritas seguradas (`held_write_answer=mirror`, reduz disputa em `buffer_cache.mutex`),
  - imagens vivas (`LiveImagePages`), keeps de uniforme (`UniformKeepPages` e `UniformPoolPages`, opt-in sob
    `uniform_keep_index=page`),
  - marcas de render (`RenderMarks`, opt-in sob `render_marks=ledger`) e reports ativos (`ActiveReportPages`).
- **Escritas da CPU do convidado:** `GPUDirtyMemoryManager` com grão padrão de 4 B (`held_write_grain=grain-4`);
  caminhos padrão para reduzir espera em `OnCPUWrite`: `cpu_write_texture_notice=map` (texturas) e
  `cpu_write_buffer_notice=self` (BW3, buffers com estado de 2 bits em `buffer_write_states.h`).
- **Leituras da CPU do convidado (`native_read_back=trap-early`):** em canais nativos Vulkan, escritas da GPU armam
  armadilhas nas páginas em vez de copiar tudo em cada fence; páginas já lidas recebem cópia adiantada e pousam em lote
  (`read_landing=batch`, teto 8 MiB/quadro e 64 em voo). Proteção seletiva por dono padrão:
  `guest_read_protection=owner` (`src/core/read_trap_pages.h`).
- **Command lists escritas pela GPU (`gpu_written_lists=indirect`):** entradas suportadas vão por draw indireto sem
  leitura de volta pela frente (`gpu_written_list_indirect.h`); demais entradas caem no `cut` (`gpu_list_reads=auto`).
- **Texturas e coletores:** mitigação padrão `contained_images=discard` e `superseded_targets=sweep` (com alarme
  `[ContainedImages]` se houver leitura posterior); coletor `collector_reach=skip-free`; transcodificação ASTC→BC na
  GPU (`bc_transcode.h`); `posted_blit=proven` opt-in (P2-B, `texture_cache/confirmed_gpu_images.h`) posta blits cuja
  imagem modificada pela GPU já foi confirmada pelo `TextureCache`.
- **Uniformes:** `uniform_keep_reuse=pool` (P2-A) é o padrão e reaproveita fatias de fast-UBO entre ticks num anel
  4×4 MiB com cache de root tables (`on` no mesmo command buffer e `off` seguem selecionáveis).

### 3.3 Shaders nativos (Switch 2) e cache em disco

- Cadeia (`src/shader_recompiler/`): decodificação Ampere (`frontend/ampere/`) → lowering para Maxwell (incluindo
  task/mesh shaders, HMMA compacto e `native_table_pointers=bind`) → IR → backend SPIR-V.
- **Cache em disco:** guarda o programa **após o lowering nativo** (`shader_recompiler/translation_revision.h`).
  - Subir `RECORD_REVISION` quando muda o lowering ou o significado do registro (invalida caches em disco).
  - Subir `TRANSLATION_REVISION` quando muda só a tradução a partir do registro (IR/backend).
  - Verificar sempre com `fingerprint.sh check` (`docs/tools.md`).

### 3.4 Políticas L4 (`src/core/policy_registry.h`)

- Fonte única de verdade das 51 políticas (`EDEN_POLICY=nome=modo,...`), lidas uma vez por processo (transação
  atômica: erro em qualquer item descarta o `EDEN_POLICY` e loga `LOG_ERROR`) e anunciadas em `[Policy] effective`.
- Muitas políticas têm modo `verify` (roda o caminho exato e compara com o relaxado, exigindo `0` divergências antes
  de virar padrão).

### 3.5 Frontend Qt, temas e depuração

- **Temas Qt (`src/yuzu/theme/`, `dist/themes/`):** interface, biblioteca e overlay orientados a manifesto JSON
  validado por `docs/config/theme-v1.schema.json`; pacotes externos em `<exe>/themes/` com override na pasta do
  usuário; buscador de metadados em `src/frontend_common/metadata_scraper/`.
- **Observabilidade:** `BackStats` em níveis `basic`/`medium`/`full` (`src/video_core/back_stats_selection.h`, onde o
  nível controla o que é **medido**, não só impresso), `ThreadBudget` no overlay (`src/common/thread_budget.h`) e
  servidor de depuração in-process (`src/core/debugger/nx2_debug_server.h`).
