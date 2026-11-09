# HMMA sem expansão gigante: desenho (planejador, 2026-11-09)

Detalha o S11 de `native-shader-gaps.md`. Classe: **localizada com desenho** (muda a geração de código de todo programa com HMMA,
mas sem thread, dono, memória ou sincronização novos). Evidência do problema: `ocarina-plan.md` O0.15 e O0.15.2.

## 1. Problema (verificado)

- O tradutor nativo baixa cada `HMMA.1688/.16816.F16` para uma sequência de instruções Maxwell (`lower_to_maxwell.h:813` em diante:
  shuffles para montar as linhas e colunas, produtos somados em f32, arredondamento a half a cada oito produtos). Cada HMMA vira centenas
  de instruções; uma rede com centenas de HMMA vira um SPIR-V de 8,2 MB com 394 mil instruções numa função só (O0.15).
- O driver da NVIDIA cai (ponteiro nulo em `nvoglv64.dll`) compilando a cena 3D do Ocarina; o compute gigante é o suspeito principal.
  O Eglantine `78743f3` relata minutos de compilação para uma rede de 372 HMMA com a mesma expansão.

## 2. Ideia: o HMMA atravessa o tradutor como uma operação, não como instruções

Hoje a expansão acontece no nível mais baixo possível (instruções Maxwell), e o tamanho cresce com o número de HMMA vezes o custo de cada um.
A forma elegante é tratar o HMMA como **uma operação de alto nível que atravessa o frontend e o IR intacta** e só vira código no backend, como
**uma função auxiliar por programa**, chamada a cada HMMA. O tamanho passa a crescer com o número de HMMA vezes o custo de uma chamada.

Isso cria uma "porta" geral para instruções do Ampere que não têm equivalente Maxwell razoável (HMMA hoje; `LDSM`/ldmatrix ou `IMMA` amanhã):
o lowering emite uma pseudo-instrução, o frontend a decodifica num opcode de IR opaco, e cada backend escolhe a implementação (função
auxiliar, recurso nativo do host quando provado equivalente, ou recusa explícita).

## 3. Mecanismo

1. **Lowering** (`lower_to_maxwell.h`, caso `0x23c`): para HMMA **sem guarda de predicado**, emitir uma pseudo-instrução numa codificação
   Maxwell livre (o Eglantine usa uma em `0x5d30…` com bits de marca; escolher uma que nosso frontend não decodifique para outra coisa e
   provar isso com teste), carregando `D`, `A`, `B`, `C` e o formato (`K = 8` ou `16`). HMMA **com guarda** mantém a expansão atual (as
   trocas entre lanes não podem rodar com parte da warp inativa), como na referência.
2. **Frontend Maxwell**: decodificar a pseudo-instrução num opcode novo de IR, por exemplo `TensorMulAddF16`, com três argumentos
   compostos (A como `U32x4`, B como `U32x2`, C como `U32x2`; o IR aceita até cinco argumentos por instrução, `ir/value.h:248`) e o formato
   numa flag; o resultado é um `U32x2` extraído para os dois registradores de `D`. Os passes de IR o tratam como opaco (sem dobra).
3. **Backend SPIR-V**: na primeira ocorrência, gerar uma função `hmma_f16_k{8,16}` (uma por formato usado no programa), com o mesmo
   algoritmo da expansão: shuffles do subgrupo para buscar os elementos de outras lanes, produtos f16 × f16 convertidos para f32, somas
   em f32 na **mesma ordem**, arredondamento a half (`RTE`) a cada oito produtos. Laços em vez de código desenrolado, com
   `FunctionControl DontInline` e `LoopControl DontUnroll` como dica ao driver. O backend já tem o padrão de função auxiliar
   (`emit_spirv_atomic.cpp:62,143`).
4. **Exatidão independente de contração:** um produto de dois f16 é **exato** em f32 (11 + 11 bits de mantissa cabem em 24), então FMA ou
   multiplicação seguida de soma dão o mesmo resultado; o que precisa ser igual é só a **ordem das somas** e os pontos de arredondamento.
   SPIR-V não reassocia somas sem decoração explícita, então a ordem escrita é a executada.
5. **Pré-condição de subgrupo:** a função supõe subgrupo de 32 lanes, todas ativas. Se o perfil não garantir 32 (`profile.h:107-120`,
   `max_subgroup_size`), recusar o HMMA com mensagem explícita, nunca rodar com outra largura (é o G2 do estudo).
6. **GLSL e GLASM:** recusa explícita com mensagem, a menos que se implemente a mesma função (não é requisito agora).
7. **Cache:** a saída do tradutor muda, então `NATIVE_TRANSLATOR_SALT` (`frontend/ampere/native.h:46`) muda no mesmo commit.

## 4. Testes e medidas

- **Bits iguais**: para `K = 8` e `K = 16`, com `C` presente e `RZ`, a função dá os mesmos bits que a expansão atual (que fica como oráculo,
  ainda usada no caso com guarda) e que a referência de CPU do teste de HMMA já existente, sobre entradas que distingam linhas, colunas e
  lanes, mais subnormais, infinitos, NaN e estouro a infinito no arredondamento a half. Execução no IR com warp de 32 lanes.
- **Mutações:** trocar A e B; pular um arredondamento; errar o índice de lane do shuffle; somar fora de ordem. Cada uma derruba.
- **Tamanho:** SPIR-V de `c2f00` e `dda00` (S7) antes e depois, no relato.
- **Regressão:** `ir_suite.sh` caso a caso contra a base; `native-shader-harness`.
- **Windows:** Ocarina abre, carrega a floresta e compila sem cair; tela de título igual; Bananza (também usa HMMA) e FE abrindo; tempo de
  compilação percebido na primeira carga.

## 5. Depois (não agora)

- **Matriz cooperativa do host** (`VK_KHR_cooperative_matrix`): pode ser muito mais rápida, mas a disposição dos fragmentos entre lanes é
  definida pela implementação e a exatidão do acumulador não é garantida pela especificação; só como política escolhida por capacidade, com
  prova de bits iguais na placa e A/B. A porta do item 2 permite acrescentá-la sem mexer no lowering.
- **Custo em tempo de execução** da chamada contra a expansão: medir no Bananza, que já roda a rede.
