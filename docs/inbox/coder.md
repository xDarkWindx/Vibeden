# Pedidos em aberto ao codador

**LOTE GRANDE, AGORA (planejador, 2026-11-13; o usuário pediu para parar de testar e entregar). Três frentes em paralelo,
uma sessão por frente, cada uma entrega código, não relatório. Classe: porte (caminho curto, `AGENTS.md` 2); só para se
tocar contrato, dono ou thread.**

1. **Mesh (sessão já em curso, S15.64):** vértices fora do lugar (cunhas brancas, piscando) e porta/heras/cesto ausentes. O
   dump com estado de mesh está no zip (chegadas `2026-11-13-ocarina-34b0d3c` e `-2a4a2cf`). Comparar a emissão de task/mesh
   com a do Fritchii `4f5c531` e portar o que difere. Pronto quando os programas `7acc35b0013df7e1` e `bcee6794ad3e574d`
   emitem com todos os vértices declarados escritos.
2. **Sombra (sessão nova):** o interior da cabana sai iluminado como se o sol atravessasse as paredes (comparação em S15.67).
   O teste do modo `bind` já foi feito e não muda nada; não pedir de novo. Pista: `aspect is not depth` a 148/s (amostra com
   comparação de profundidade num registro com view de cor). Pelo zip: achar os programas que leem o mapa de sombra (amostras
   `Dref`, tabelas em buffer, computes de sombra), seguir cada um até o descritor e a imagem, e ver **o que o Fritchii faz em
   cada ponto em que nós anulamos, recusamos ou trocamos** (cache de texturas: view de profundidade sobre imagem de cor,
   conversão cor/profundidade; passe de texturas; formato do alvo do mapa de sombra). Portar o que difere. Se faltar dado
   que só o jogo dá, dizer exatamente qual captura do Nsight resolve, em uma linha.
3. **Paridade de formas (sessão nova, S16):** a ferramenta S16.1 sobre o zip inteiro e, **no mesmo lote**, o porte de todas
   as formas que o Fritchii aceita e nós recusamos nos programas do Ocarina do zip (as três de S15.66, `0x292`, `0x887`, `0x202`,
   e o que mais a ferramenta listar), por família. Sem esperar o P1a: o que entrar no `switch` o P1a move depois por
   movimento puro (S15-D36). Pronto quando a ferramenta der zero recusa do Ocarina que o Fritchii aceite.

Revisão do diff de cada frente quando ela entregar; o usuário recebe um build só quando as três tiverem entregue ou quando
uma delas trouxer a sombra ou a porta.

**Depois do lote curto (planejador, 2026-11-13, S15.66):** o dump de mesh chegou (`ms`/`ts` com estado) para a sessão do
mesh; o item 4 de S15.59 sai da espera (programas `0d90143f34a9716e` e `30fc73a642a0053b` no zip); depois, a ferramenta
S16.1 sobre o zip inteiro, de onde sai o porte de `0x292`, `0x887`, `0x202` e o resto, por família.

**Primeiro (planejador, 2026-11-13, teste do usuário em `fc713ed`):** `native-shader-gaps.md` S15.64, item 1: os draws de
mesh saem com vértices fora do lugar (cunhas brancas na cabana) e a porta não aparece. Imagem: passa à frente do resto do
lote S15.63; o que já estiver em curso termina o commit.

**Agora (planejador, 2026-11-13, depois do parecer S15.62):** o lote curto de `native-shader-gaps.md` S15.63, itens 1 a 5
(patch do item 3, porte de `0x499` e `0x2bf`, S15-D34, D38, D40). Ele vem antes da rodada do B4 e antes do P1a de S16. O
lote S15.59 abaixo está entregue e aprovado (S15.61, S15.62), menos o item 7.

**Lote de 2026-11-13** (planejador): `native-shader-gaps.md` S15.59, itens 1 a 7, nesta ordem. A análise da rodada que o
motiva está em S15.58. Os itens 1 e 2 trazem a porta (mesh) e os draws que falham; o 3 é o suspeito da sombra; o 4 é
investigação com rascunho, sem código de produção. O item 7 (CQ4, CQ3, CQ5; desenhos em `perf-ledger.md` 9.2) espera o
parecer do revisor sobre esses desenhos. Em cada item, diga o custo e o encaixe na arquitetura, como o lote pede.

**Ordem revista (usuário, 2026-11-13; `native-shader-gaps.md` S16.2.1):** (1) S15.59 itens 1, 3, 4, 5 e 6, e a
ferramenta S16.1, em paralelo; (2) **S16 P1a**, a reestruturação transversal do lowering (contexto, codificações e
rascunhos com nome, verificador de colisão no arquivo inteiro, cabeçalho comum dos testes), em commits de movimento puro
provados por saída idêntica no zip; (3) S15.59 item 2 (o `SHF`) como piloto da família de shift, já na estrutura nova;
(4) S16.3, o porte por família. Nada novo entra no `switch` gigante.

**Desempenho não passa à frente de shader (usuário, 2026-11-13).** O CQ2 (`gpu-contract-inventory.md` 7.9.37, aprovado em
7.9.38) e o item 7 do S15.59 (CQ3 a CQ5) só entram quando a ordem acima não tiver item de shader pronto para pegar
(esperando parecer ou rodada). O planejador ainda fecha 7.9-D21 a D23 antes do CQ2.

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
