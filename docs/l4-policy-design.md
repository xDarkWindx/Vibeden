# L4 mínima: registro de políticas (pedido de desenho)

**Resumo normativo (2026-11-07).** Pedido do planejador ao codador, sobre `ce2bac0`. Nada implementado. O rumo está em
`architecture-plan.md` 3.5 e 5.1 (passo 2). Este documento é o pedido; o desenho do codador entra na seção 5.

**Classe: contrato.** A L4 não muda nenhum padrão, mas passa a ser a fonte de configuração dos caminhos reais, e um erro de
resolução troca o comportamento em silêncio. Pelo `AGENTS.md` 2 (na dúvida, a classe de cima), o fluxo é: desenho revisado,
revisão do diff e validação medida.

## 1. O aceite do passo (`architecture-plan.md` 5.1)

1. **Reproduz o preset atual:** sem nenhuma variável, todo caminho migrado se comporta exatamente como hoje.
2. **Mostra os valores efetivos:** uma linha no log (ou um bloco curto) diz, para cada política, o modo, a origem (padrão,
   preset, `EDEN_POLICY`, apelido) e a classificação. É emitida depois de o log existir: a linha de início `held_write_grain`
   já se perdeu uma vez por isso (`history/planner-2026-11.md` 4.1).
3. **Permite mudar uma escolha suportada sem editar código:** `EDEN_POLICY=nome=modo,...`.
4. **É consumida pelos caminhos reais:** uma tabela que só documenta os `getenv` não entrega a bissecção.

## 2. O que existe hoje (verificado em `ce2bac0`)

Leituras de `EDEN_*` no código de produção (`getenv`):

| Variável | Onde | Natureza provável (o desenho confirma) |
| --- | --- | --- |
| `EDEN_DIRTY_GRAIN` | `core/gpu_dirty_memory_manager.h` | política (`held_write_grain`); resolvedor de três estados já existe |
| `EDEN_HELD_WRITE_MERGE` | `video_core/held_write_merge.h` | política (junção das escritas seguradas) |
| `EDEN_GPU_SPLIT` | `video_core/gpu_split.cpp` | política (`split`); muda em fronteira de execução (`MaybeStart`) |
| `EDEN_GPU_HIGH_PARTS` | `video_core/accuracy_parts.h` | partes do nível High; interage com `gpu_accuracy` (dinâmico) |
| `EDEN_NX2_MACRO_REFRESH` | `video_core/accuracy_parts.h` | política opt-in (`macro_params`) |
| `EDEN_FLUSH_DRAWS` | `renderer_vulkan/vk_rasterizer.cpp` | política numérica, padrão por classe de título |
| `EDEN_MME_JIT` | `video_core/gpu_split.cpp`, `macro_turing_jit.h` | política (interpretador ou JIT) |
| `EDEN_NATIVE_FRONTEND` | `shader_recompiler/frontend/ampere/translate.cpp` | política (frontend de shaders) |
| `EDEN_INLINE_DEFER` | `renderer_vulkan/vk_rasterizer.cpp` | experimento |
| `EDEN_NX2_RESETFIX` | `renderer_vulkan/vk_rasterizer.cpp` | a confirmar |
| `EDEN_NX2_VDEC_EOS_RELEASE_NOW` | `core/hle/service/am/service/native_video_decoder.cpp` | a confirmar |
| `EDEN_NO_HEAP_REUSE` | `texture_cache/compact_texture_table.h` | ferramenta de investigação |
| `EDEN_CPU_WRITE_PAGES` | `core/memory.cpp` | experimento **rejeitado** (`env-switches.md`); destino a decidir |
| `EDEN_BACK_THREAD_STATS`, `EDEN_TEXTURE_TABLE_STATS`, `EDEN_LIST_DIAG*` | vários | diagnóstico, não política |
| `EDEN_WINDOW_TITLE` | frontend SDL | interno do frontend |

Também é escolha efetiva, mas vem das configurações do usuário, não do ambiente: `gpu_accuracy` (High desliga o split e
liga as partes de `accuracy_parts.h`), `disable_buffer_reorder` e as demais de `Settings`. Os efeitos do nível High estão
listados em `architecture-plan.md` 3.5.

Fronteiras já conhecidas (`implementation-plan-audit.md` A7): `SessionHeldWriteGrain` e `SessionHeldWriteMerge` são fixos
por processo; `HighAccuracyPartsMask` é estático, mas o nível High é consultado a cada uso; `GpuSplit::MaybeStart` checa o
nível e pode parar e reiniciar o split.

## 3. O que o desenho decide

1. **Inventário completo:** cada chave acima, mais as de `Settings` que selecionam comportamento de GPU e memória. Para
   cada uma: natureza (política, experimento, diagnóstico, interna); modos que **existem de fato**; padrão (inclusive o que
   depende da classe de título, como `EDEN_FLUSH_DRAWS`); quando é lida; quem consome; e em que fronteira pode mudar
   (processo, partida, ponto quiescente, a cada uso).
2. **O recorte mínimo:**
   - o que entra agora: no mínimo `held_write_grain`, com `EDEN_DIRTY_GRAIN` como apelido (`architecture-plan.md` 5.1);
   - o que fica para depois, com o motivo.

   Um critério possível para entrar agora: escolhas já fixas por processo ou por partida, cujo consumo dá para trocar sem
   mexer em fronteira de execução. O nível `gpu_accuracy` e o split **não entram como migração** se exigirem redesenhar
   fronteiras. Se não entrarem, aparecem no resumo efetivo como leitura.
3. **O registro:** nome estável; modos implementados; padrão; classificação (compatibilidade, experimental, garantia
   validada); restrições entre modos; fronteira.
4. **A resolução:** preset, `EDEN_POLICY`, apelidos e `Settings`, com precedência explícita e testada.
   - Reaproveite o padrão de três estados já validado (ausência, valor válido, erro que desliga ou falha visível), do
     `ResolveHeldWriteGrain` e de `list-diag-design.md` 12.2. Não nasce um segundo parser com outra semântica.
   - Opção desconhecida, modo inexistente ou combinação não suportada: erro claro, no nível certo (`AGENTS.md` 5.1).
     Nunca é ignorada, nem aplicada pela metade.
5. **O consumo:** campos tipados, resolvidos fora do caminho quente. Nada de busca por string, nem mapa por draw. Diga o
   que muda em cada consumidor migrado e prove que o valor efetivo é o mesmo de hoje.
6. **A observação:** a linha (ou bloco) de configuração efetiva, onde é emitida, em que nível e como o `vibeden.ps1`/`.info`
   a encontra. Saber o modo ativo não exige contador por uso.
7. **Testes no harness:**
   - resolução (precedência, apelido contra `EDEN_POLICY`, erro, combinação proibida);
   - equivalência do preset com os valores de hoje, para cada política migrada;
   - duas partidas no mesmo processo, quando a fronteira for por partida;
   - cada teste falha sem o código correspondente (`AGENTS.md` 5.3), com mutações.
8. **Validação no Windows:** sem variável, o log mostra o preset e o comportamento é o de hoje. Com
   `EDEN_POLICY=held_write_grain=legacy-64`, o efeito é igual ao de `EDEN_DIRTY_GRAIN=64`. Com uma opção inválida, o erro
   aparece. A/B do caminho comum (`dev` antes contra depois, FE, tempo da trás por draw), porque o consumo troca de fonte.
9. **Destino das chaves:** cada chave temporária ganha destino registrado (`AGENTS.md` 5.7). O `EDEN_CPU_WRITE_PAGES`
   rejeitado é removido ou fica marcado como rejeitado. Os apelidos têm data ou condição de saída.

**Não faz:** mudar padrão de comportamento; aposentar `EDEN_GPU_HIGH_PARTS` ou redefinir o preset `accurate` (só depois de
mapear todos os efeitos do High, `architecture-plan.md` 3.5); a L5; o roteiro do agente (é documentação; o planejador o
escreve depois do registro existir).

## 4. Leitura para o codador

`AGENTS.md`; `docs/handoff-coder.md`; `architecture-plan.md` 3.5 e 5.1; `implementation-plan-audit.md` A7; `env-switches.md`;
`list-diag-design.md` 12.2 (o resolvedor de configuração de três estados); `core/gpu_dirty_memory_manager.h`
(`ResolveHeldWriteGrain`, `SessionHeldWriteGrain`).

## 5. Desenho (codador)

(a preencher)
