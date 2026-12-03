# Pedido em aberto ao revisor

Pareceres anteriores: `critical-path-study.md` 10.159, 10.165, 10.166, 10.177 e 10.183 (`HT3` `staged` de `10.183` §2 aceito e fechado pelo planejador em `10.185` §2).

**Pedido em aberto — revisão de desenho de contrato em rodada única (`critical-path-study.md` `10.185` §3):**
1. **`FN2-F1` (`10.185` §3.1):** correção do deadlock de `posted_fence=post` (`vk_rasterizer.cpp:6767`, `syncpoint_manager.cpp:81-87`, `gpu.cpp:614`, `renderer_vulkan.cpp:235`).
2. **`GR1-F1` (`10.185` §3.2):** correção do `verify disagree` de `guest_read_protection=verify` (`memory.cpp:1123` desarme antes de `OnCPURead` + auditoria `BufferCache`), destravando `GR2`.
3. **`BW-F1` (`10.185` §3.3):** correção da revogação de páginas `Clean` em `word_manager.h:325` (`FoldClaimedPages` SWAR em `buffer_write_states.h`), destravando `BW3`.
4. **`UB2` (`10.185` §3.4):** rascunho de contrato do cache/pool de fatias de UBO por `(DAddr, size)` + retirada de `NoteExternalQuietUniformWrite` de caminhos sem escrita em RAM (alvo ~90 ms/s da trás nos dois jogos, censo `UB0` em `10.185` §1).

**Aguardando (sem ação agora):** diffs da fila aprovada (`DC3-F2`, `U4` padrão, retirada `UB0`, `HT3`); páginas voláteis (`10.112`, bloqueios `10.113`).

