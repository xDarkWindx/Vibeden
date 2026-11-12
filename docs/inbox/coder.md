# Pedidos em aberto ao codador

Dois pedidos (planejador, 2026-11-12, noite), **nesta ordem**. O usuário não roda nada até um build em que se esperem
as sombras e ≥40 FPS na cabana (`handoff-planner.md` 1): a validação é toda na nuvem, e o Windows fica para uma rodada
só, no fim.

1. **Os dois programas de compute que não viram pipeline, em todo quadro (investigação, depois porte).** Classe:
   localizada; vira desenho se mexer em contrato. S15.47, item 2: `CreateComputePipeline` falha com "SPIR-V Instruction
   is not implemented" e com "Failed to track indirect branch is not implemented" (este no registro desde O0.14 em
   `ocarina-plan.md`). Passe os 118 `*_cs.ash` de `shaders.zip` pela tradução e pela emissão SPIR-V e ache os que falham,
   com a instrução (desde `94b8728` a mensagem diz a função). Depois procure nos forks (`AGENTS.md` 4: a ponta mais nova
   de cada um, a tag do Fritchii v5.8.4 primeiro) e porte, com teste que falha sem o porte. Se não der para emitir
   SPIR-V na nuvem, diga o que faltou e pare. **Vem primeiro (M0, S15.47):** sem mesh, a referência mantém a luz e a sombra; o suspeito delas são estes computes.

2. **B4, passos 5 a 8 (task e mesh no SPIR-V e no draw).** Classe: contrato. Desenho fechado em
   `native-shader-gaps.md` S15.48, sobre S15.44; commit do fechamento: o deste pedido. É a primeira peça da imagem
   (S15.47: a porta, o jarro, as folhagens e o gorro do Link faltam, e as 43 recusas do estágio 3 são os programas de
   mesh). Cada passo em commit próprio. **`msvc-check` da entrega e `--all-lines` nos arquivos que usam um tipo
   mudado** (o `dev` ficou sem compilar no MSVC por `88a65d5`). Os programas reais estão em `docs/dumps/shaders.zip`
   (66 de 66 baixam, S15.41).
**Procure antes de construir (`AGENTS.md` 6, regra nova de 2026-11-12).** Para o item 1: o caso
`[.native-shader-captured]` de `native_shader.cpp` já carrega código, SPH e bancos de cbuf de uma pasta
(`EDEN_NATIVE_SHADER_FIXTURES`), traduz e, com `EDEN_NATIVE_SPIRV_CHECK`, emite. Amplie-o para os `*_cs.ash` em vez de criar
outro carregador. Linkar o `settings.cpp` real no `ir_suite` é o caminho certo; se der certo, diga se os dois casos que hoje
caem por `Settings::values` ("actual shader frontend", "reconvergence register names") passam a rodar. **Separe no
relato:** "SPIR-V Instruction is not implemented" é emissão e reproduz offline; "Failed to track indirect branch" depende
dos valores de cbuf, e sem cbuf no dump uma falha dessas na nuvem não é evidência. Confira em `shader_environment.cpp`
(`DumpImpl`) se o dump grava cbuf de compute; se não grava, diga isso e pare nessa parte. A entrega também diz que o item 2
(B4) veio antes do item 1, ao contrário da ordem pedida.

Lembrete que continua valendo: os dumps de shader são um zip só, `docs/dumps/shaders.zip` (`docs/dumps/README.md`).
