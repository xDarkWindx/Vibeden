# Pedidos em aberto ao codador

Os dois pedidos anteriores foram entregues (B4 passos 5 a 8, S15.49; computes recusados, S15.50) e estão com o revisor.
Dois pedidos novos, localizados, **nesta ordem** (planejador, 2026-11-12; decisões em `native-shader-gaps.md` S15.51):

1. **S15-I1:** nas palavras nativas do programa `af644fe46c59ff88`, quais registradores o `RED`/`ATOM` de float lê para
   endereço e valor, contra o NAK (`sm70.rs`) e o lowering do Eglantine. A palavra alta `0x3F800000` (1,0f) do endereço
   sugere operando trocado. Se estiver, corrija no lowering, com teste de valor que distinga endereço de valor; diga se o
   porte de `c9cc7f3` continua necessário.
2. **S15-I3:** `DefineGlobalMemoryFunctions` usa `uniform_types.U32` sem garantir a definição (aborta no Sirit em Debug,
   SPIR-V com id 0 em Release). Garanta o tipo sempre que a função for emitida, com teste que aborta sem a correção
   (os programas `0e75618569a14bc4` e `e70c1edef804b617` do zip, pelo caso estendido).

S15-I4 (o programa de mais de 120 s) só se sobrar tempo: medir onde o tempo vai, sem consertar.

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
