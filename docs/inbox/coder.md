# Pedidos em aberto ao codador

Pareceres de `8e5cd7c7` e decisões em `native-shader-gaps.md` S15.52 (planejador, 2026-11-12). **Nesta ordem:**

1. **S15-B7, o caso de compute na fase certa (localizada).** O `[.native-shader-captured]` carrega cada `*_cs.ash` no
   endereço em que foi gravado (`0x50` num título nativo: `ComputeEnvironment`, `DumpImpl`) e **falha se a fase estiver
   errada** (por exemplo, exige zero em toda posição de escalonamento do arquivo lido). Refaça S15.50 sobre a rodada nova
   e diga o porte `c9cc7f3` como emissor sem ocorrência demonstrada. Os pedidos S15-I1 e S15-I4 caíram (S15.52).
2. **S15-I3 com a lista nova:** `2d26fefebaf3b6d2`, `2fc477c1ee510edb`, `b55180d4c7cee40a`, `bbb043c34e2d2e47` abortam
   no Sirit (`OpAccessChain` com tipo de id 0 em `DefineGlobalMemoryFunctions`). Garanta o tipo sempre que a função for
   emitida, com teste que aborta sem a correção.
3. **B4, delta de S15-B6 e as deixas incorporadas (contrato; S15.52):** os quatro limites combinados e de saída em
   `Limits`/`CheckPipeline`, com caso no limite e um acima e mutação; S15-D23 (linha mantida sem saída, aviso e contador),
   D26 (aviso na primeira ocorrência de cada aproximação), D27 (log do cabeçalho não mapeado limitado), D28 (sujar os
   quatro estados ao sair de mesh), D29 (`OpUMin` da contagem da task com `maxMeshWorkGroupCount`), D30 (no relato).
   **Aproveitando a obra (maus cheiros, `history/code-smells-2026-11-12.md` 6):** Smell-D6 (`drawing_indirect` e
   `drawing_instances` por argumento) e Smell-D7 (grupos de mesh sem a conversão de quads de `MakeDrawParams`, ou o
   relato diz por que ela é certa). No item 1, o caso dos dumps vai para arquivo próprio (Smell-D12).
4. **Depois, se der: S15-D33**, metadados do dump ao lado do `.ash` (endereço inicial, deslocamento, workgroup, memória
   compartilhada, `cbuf_values`), lidos pelo caso.
5. **Lote localizado de falha silenciosa e log sem limite** (depois dos anteriores; `history/code-smells-2026-11-12.md`
   6): Smell-D2, Smell-D3 (só o log), Smell-D4 com Smell-D19, Smell-D20 com Smell-D21, Smell-D8. Um commit por cheiro.

**Seu handoff passa do teto (revisão de rotina, Rot-D4: 132 linhas, teto 40, `handoff-template.md` 1.8):** no fim da
próxima entrega, deixe-o com só o estado atual e ponteiros; o resto vai para `history/` sem mudar texto.

**Procure antes de construir (`AGENTS.md` 6, regra nova de 2026-11-12).** Para o item 1: o caso
`[.native-shader-captured]` de `native_shader.cpp` já carrega código, SPH e bancos de cbuf de uma pasta
(`EDEN_NATIVE_SHADER_FIXTURES`), traduz e, com `EDEN_NATIVE_SPIRV_CHECK`, emite. Amplie-o para os `*_cs.ash` em vez de criar
outro carregador. Linkar o `settings.cpp` real no `ir_suite` é o caminho certo; se der certo, diga se os dois casos que hoje
caem por `Settings::values` ("actual shader frontend", "reconvergence register names") passam a rodar. **Separe no
relato:** "SPIR-V Instruction is not implemented" é emissão e reproduz offline; "Failed to track indirect branch" depende
dos valores de cbuf, e sem cbuf no dump uma falha dessas na nuvem não é evidência. Confira em `shader_environment.cpp`
(`DumpImpl`) se o dump grava cbuf de compute; se não grava, diga isso e pare nessa parte. A entrega também diz que o item 2
(B4) veio antes do item 1, ao contrário da ordem pedida.

**Sobre o `GlobalAtomicAddF32` do item 1 (planejador, 2026-11-12, lido em `emit_spirv_atomic.cpp` e
`spirv_emit_context.cpp`):** portar pelo mesmo caminho dos atômicos globais inteiros (`global_atomic_funcs` com `define_body`,
corpo de compare-exchange como o `f32_add_cas` do storage) está de acordo. A entrega precisa ainda:
1. **Dizer por que o `GlobalMemoryToStorageBufferPass` não converteu** esse atômico (a forma do endereço) e se consertar o
   passe seria o caminho melhor. Convertido, o atômico vira operação direta num storage buffer; pelo caminho global, cada
   atômico percorre todos os buffers candidatos (no nativo, escolhe a base mais próxima abaixo do endereço) antes do laço
   de compare-exchange. Se o passe não puder converter, o porte do caminho global fica, com o motivo escrito.
2. **Dizer o que acontece quando nenhum buffer candidato contém o endereço.** No caminho nativo de `define_body`, um
   endereço abaixo de todas as bases não acessa nada, e o atômico devolve o valor padrão sem efeito. Isso já vale para os
   atômicos inteiros, mas é falha silenciosa (`AGENTS.md` 5.1). Escreva isso no relato como limitação conhecida, com o
   teste que a mostra, para o revisor e o planejador decidirem.
3. **Teste que falha sem o porte:** no mínimo, o compute que hoje falha emite e passa no `spirv-val`; se o executor de
   valor alcançar, um caso de soma.
Desempenho, para depois e não nesta entrega: o atômico float nativo (`VK_EXT_shader_atomic_float`,
`shaderBufferFloat32AtomicAdd`, presente na placa do usuário) no lugar do compare-exchange, no storage e no global. Está no
mapa de `perf-ledger.md`.

Lembrete que continua valendo: os dumps de shader são um zip só, `docs/dumps/shaders.zip` (`docs/dumps/README.md`).
