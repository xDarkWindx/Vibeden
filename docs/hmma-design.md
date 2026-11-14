# HMMA sem expansão gigante: desenho (planejador, 2026-11-09)

Detalha o S11 de `native-shader-gaps.md`. Classe: **localizada com desenho** (muda a geração de código de todo programa com HMMA,
mas sem thread, dono, memória ou sincronização novos). Evidência do problema: `ocarina-plan.md` O0.15 e O0.15.2.

| Item | Estado | Quem age | Parecer |
| --- | --- | --- | --- |
| AMD.1 | `aprovado`; falta rodada FE na RX 9070 XT e controle na RTX | usuário | Pedido AMD.2; roteiro em `windows-pending.md` |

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

## Nota de 2026-11-13: a pré-condição de 32 lanes numa placa AMD (planejador; log do usuário; nada a corrigir agora)

**O que aconteceu.** O usuário rodou o Fire Emblem no `dev` de `daa290cd` numa **RX 9070 XT** (driver AMD 2.0.416; o log
está em `docs/logs/2026-11-13-fe-amd-daa290cd/`) e o jogo não desenha. No log (verificado): 10 pipelines de compute
recusados com `Software HMMA requires a guaranteed 32-lane subgroup with shuffle support` e, em seguida, 73 dispatches
pulados (`Native compute shader rejected: Native compute pipeline unavailable`). É a recusa do item 5 da seção 3 agindo
como desenhada: ruidosa, com o motivo, em vez de rodar a conta com outra largura. Na RTX 5060 Ti o subgrupo é de 32
exatos (mínimo e máximo, `docs/reference/host-rtx5060ti-610.88/`), por isso lá passa.

**Onde está a condição** (`backend/spirv/emit_spirv_tensor.cpp`): recusa se `max_subgroup_size != 32`, se
`warp_size_potentially_larger_than_guest` (`!subgroup_size_control || maxSubgroupSize > 32`, `vulkan_device.cpp`), se o
estágio não tem subgrupo ou se o shuffle é dado como quebrado. Numa placa com subgrupo máximo de 64 as duas primeiras
valem. **Possível folga, não conferida:** o pipeline de compute já pede `requiredSubgroupSize = 32`
(`vk_compute_pipeline.cpp`, `VkPipelineShaderStageRequiredSubgroupSizeCreateInfoEXT`); se o driver aceitar 32 como tamanho
exigido em compute (`minSubgroupSize ≤ 32` e o estágio em `requiredSubgroupSizeStages`), o subgrupo **fica** garantido em 32
mesmo com máximo 64, e a recusa estaria mais estreita que o necessário. Falta o `vulkaninfo` dessa placa para saber.

**Para o desenho de quem mexer nisto (usuário: "não é pra arrumar agora, apenas considerar no desenho se for preciso"):**
1. a largura do subgrupo é propriedade do host, não constante: todo caminho que conta lanes (HMMA por software, as
   operações de warp, task e mesh) precisa dizer o que faz com 64, e a decisão "garantido em 32" deve olhar o tamanho
   **exigível** no estágio, não só o máximo do dispositivo;
2. a referência tem um segundo caminho de HMMA que não depende de subgrupo de 32 (`support_cooperative_hmma*` em
   `profile.h` e `emit_spirv_tensor.cpp` da `fritchii-v5.8.4`; não lido a fundo) e desenha task e mesh por compute onde
   não há `VK_EXT_mesh_shader` utilizável (`32f61894eb`); o mesmo log mostra `Task and mesh shaders: off (AMD driver)`,
   então o Ocarina também perderia os draws de mesh nessa placa;
3. o mesmo log do FE tem `image view index … is past the pool` (24) e `sampler index … is past the pool` (22), o aviso de
   `native-shader-gaps.md` S15.75: no FE acontece, com a view e o sampler nulos ligados. Pista de imagem do FE, não medida
   na NVIDIA.

## Pedido: HMMA por software em placa com subgrupo máximo maior que 32 (planejador, 2026-11-13; usuário: "o emulador tem que rodar na segunda fabricante de GPU")

**Classe: localizada**, se a etapa 1 bastar (uma condição do backend passa a olhar o tamanho de subgrupo exigível; nenhum
contrato, dono ou thread muda). **Vira contrato e para** se for preciso o caminho da etapa 2.

**Problema verificado:** a nota de 2026-11-13 acima (FE na RX 9070 XT: 10 pipelines de compute recusados, 73 dispatches
pulados; log em `docs/logs/2026-11-13-fe-amd-daa290cd/`).

**Etapa 1 (o pedido): a garantia de 32 lanes pelo tamanho exigido.**
- O que decide: se, na placa, o pipeline consegue **exigir** subgrupo de 32 no estágio do programa
  (`VK_EXT_subgroup_size_control`: `minSubgroupSize ≤ 32 ≤ maxSubgroupSize` e o estágio em `requiredSubgroupSizeStages`).
  O `vk_compute_pipeline.cpp` já passa `requiredSubgroupSize = 32` quando há controle de tamanho; conferir a condição
  exata e se ela cobre o caso.
- Mudança: o perfil ganha a informação "32 lanes garantidas neste estágio" (derivada do dispositivo, por estágio), e
  `emit_spirv_tensor.cpp` recusa só quando ela é falsa. `max_subgroup_size != 32` e
  `warp_size_potentially_larger_than_guest` deixam de recusar sozinhos quando o tamanho exigido garante 32. O programa
  emitido precisa pedir o que a garantia supõe (se depender de `VK_PIPELINE_SHADER_STAGE_CREATE_REQUIRE_FULL_SUBGROUPS`,
  conferir e dizer).
- **Não muda:** nada na NVIDIA (o perfil já garante 32); a recusa continua, com a mesma mensagem, onde 32 não pode ser
  exigido; nenhuma conta do HMMA; as operações de warp fora do HMMA (ficam para um item próprio, com o mesmo critério).
- **O `vulkaninfo` da RX 9070 XT chegou em 2026-11-13** (`docs/reference/host-rx9070xt-2.0.416/`, tabela em
  `docs/reference/README.md`; conferido no arquivo): subgrupo 64, **mínimo 32**, máximo 64; `subgroupSizeControl` e
  `computeFullSubgroups` presentes; tamanho exigível em **fragmento, compute, task e mesh**. Logo a etapa 1 cobre a
  placa em compute. Atenção a duas diferenças do mesmo perfil que o caminho do HMMA pode tocar:
  `maxComputeSharedMemorySize` 32.768 (49.152 na NVIDIA) e alinhamento mínimo de storage 4 (16 na NVIDIA).
- Testes: os casos de HMMA que já existem (`tools/native-hmma-harness`, casos de `native_shader.cpp` com o perfil em
  modos) ganham um perfil "máximo 64, 32 exigível" (aceita, mesma emissão do perfil de 32) e um "máximo 64, 32 não
  exigível" (recusa); cada um falha sem a mudança. `CACHE_VERSION` não muda (nenhum programa aceito hoje muda de saída).
- Windows: o FE na RX 9070 XT deixa de recusar os 10 pipelines; conferir a imagem. Na RTX 5060 Ti, nada muda.

**Etapa 2 (não é este pedido; só se a etapa 1 não cobrir a placa):** o segundo caminho de HMMA da referência
(`support_cooperative_hmma*`, `emit_spirv_tensor.cpp` da `fritchii-v5.8.4` e do Lichii) ou uma versão nossa que faça a
conta por invocação sem depender da largura do subgrupo. Pede desenho.

**Fronteira com o trabalho em curso (para não conflitar):** a outra frente está em `src/shader_recompiler/frontend/ampere/`
(o lowering), `src/tests/video_core/native_lowering/`, `tools/native-lowering-diff/` e `tools/native-shader-harness/`.
Este pedido fica em `src/shader_recompiler/backend/spirv/emit_spirv_tensor.cpp`, `src/shader_recompiler/profile.h`,
`src/video_core/vulkan_common/vulkan_device.*`, `src/video_core/renderer_vulkan/vk_pipeline_cache.cpp` e os pipelines, e
nos testes de HMMA. Em `src/tests/video_core/native_shader.cpp` acrescentar casos **junto dos de HMMA**, sem reordenar o
arquivo. Trabalhar num branch próprio (`amd-hmma`, criado do `dev`), não fazer push no `dev`: o planejador integra.


### Pedido AMD.1 Relato: HMMA por software aceito onde o estágio exige 32 lanes (codador, 2026-11-13; `395f698..2f6818d`)

```text
Item: HMMA por software em placa com subgrupo máximo maior que 32 (etapa 1). Commits: `395f698..2f6818d` (2 commits). Relato: `hmma-design.md` esta seção.
Harnesses: native-hmma-harness run.sh: 5 casos (4 passaram, 1 pulado sem NATIVE_HMMA_DUMP_DIR) / 448.987 asserções, spirv-val vulkan1.2 nos módulos; ir_suite com NATIVE_IR_BACKEND_OBJ: "Native compact HMMA*" e "Compute ballot reduction*", 2 casos / 1.485.992 asserções.
Mutações: 8 de 8 derrubadas por asserção (5 antigas, a de recusa com a âncora nova, e 3 novas da condição por estágio); controle 0 de 3.
msvc-check: 395f698: 5 file(s): 5 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_pipeline_cache.cpp e vulkan_device.cpp (só pelo msvc-check, os dois "checked").
Só o Windows confirma: o FE na RX 9070 XT deixa de recusar os 10 pipelines de compute e os 73 dispatches; a imagem; a linha "Subgroup size:" do log; na RTX 5060 Ti nada muda.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (o perfil é montado uma vez; a condição roda na tradução).
Lacunas locais decididas: nome `required_guest_warp_size_stages` e `Profile::GuaranteesGuestWarpSize`; caso novo em `native_hmma.cpp`, ao lado do de recusa; a linha de log no dispositivo.
Parei por: fim da entrega.
```

**O que mudou.**
- `shader_recompiler/profile.h`: campo `required_guest_warp_size_stages` (um bit por `Shader::Stage`) e
  `GuaranteesGuestWarpSize(stage)`: verdadeiro se o estágio tem subgrupo e (o dispositivo é de 32 exatos, como antes,
  ou o bit do estágio está ligado).
- `backend/spirv/emit_spirv_tensor.cpp`, `DefineSoftwareMatrixFunctions`: a recusa troca `SupportsSubgroupStage`,
  `max_subgroup_size != 32` e `warp_size_potentially_larger_than_guest` por `!GuaranteesGuestWarpSize(program.stage)`;
  SPIR-V 1.3 e shuffle quebrado continuam recusando; mensagem igual.
- `renderer_vulkan/vk_pipeline_cache.cpp`: o bit de compute liga com `IsExtSubgroupSizeControlSupported()` e
  `IsGuestWarpSizeSupported(VK_SHADER_STAGE_COMPUTE_BIT)`. Nenhum estágio gráfico: o `subgroup_size_ci` de
  `vk_graphics_pipeline.cpp` existe mas não é encadeado (`[[maybe_unused]]`), então nada garante 32 lá, mesmo com
  fragmento, task e mesh em `requiredSubgroupSizeStages` na AMD.
- `vulkan_common/vulkan_device.cpp`: uma linha `Subgroup size: default …, size control …, (min … max …, required-size
  stages …), subgroup stages …` depois da decisão sobre `VK_EXT_subgroup_size_control`, para a próxima rodada dizer de
  qual lado da condição a placa caiu (o log do FE na AMD não tinha isso).

**Por que a garantia vale (verificado no código).** `ComputePipeline` encadeia `requiredSubgroupSize = GuestWarpSize`
quando o dispositivo tem controle de tamanho e o programa usa operações de warp (`vk_compute_pipeline.cpp`,
`uses_warp_ops`); `TensorMulAdd` marca `uses_subgroup_invocation_id` e `uses_subgroup_shuffles`
(`collect_shader_info_pass.cpp`). `extensions.subgroup_size_control` já exige `minSubgroupSize ≤ 32 ≤ maxSubgroupSize`
(`vulkan_device.cpp`). Com o tamanho exigido, o `SubgroupSize` do programa é 32 pela especificação. A RX 9070 XT
(`docs/reference/host-rx9070xt-2.0.416/`, conferido no JSON): mínimo 32, máximo 64, `subgroupSizeControl`, compute em
`requiredSubgroupSizeStages`; cai na condição. Que o driver da AMD habilita a extensão por esse caminho é hipótese
apoiada no fato de a NVIDIA passar pelo mesmo código (sem ele o perfil de 32 exatos também recusaria lá).

**`REQUIRE_FULL_SUBGROUPS`, como o pedido manda dizer.** A garantia de largura não depende dele. O que ele daria é
"todas as 32 lanes ativas" quando `local_size_x` é múltiplo de 32; a função supõe isso (item 5 da seção 3), mas nenhum
perfil o garante hoje, nem o da NVIDIA (o pipeline nunca passa a flag). A suposição é a mesma nos dois fabricantes; a
AMD tem `computeFullSubgroups`. Fica como deixa para o planejador, fora deste pedido.

**As duas diferenças do perfil que o pedido aponta.** A função auxiliar só usa variáveis `Function` (acumuladores e
contador; `emit_spirv_tensor.cpp`), sem memória compartilhada nem storage, então `maxComputeSharedMemorySize` 32.768 e o
alinhamento 4 não a afetam. Se os programas do FE cabem em 32 KiB de memória compartilhada é outra pergunta, que só a
rodada responde.

**Testes.** `native_hmma.cpp`, caso "Compact HMMA accepts a 64-lane device only where the stage can require 32 lanes":
perfil máximo 64 com o bit de compute emite o mesmo módulo, palavra a palavra, que o perfil de 32; sem o bit, num
programa de fragmento, sem subgrupo no estágio, com shuffle quebrado e com SPIR-V 1.0, recusa (com a mensagem). No caso
de execução, a chamada passou a registrar a recusa como falha de asserção (antes virava exceção, que o executor não conta).
Mutações novas em `mutants.py` (cópias mutadas da lógica de `GuaranteesGuestWarpSize` no lugar da chamada, para só o
objeto do tensor ser recompilado): bit exigido ignorado (é a condição antiga: o caso novo cai), bit aceito para qualquer
estágio (cai pelo fragmento), caminho de 32 exatos removido (caem o caso de execução e o novo). **Fora do conjunto:** tirar
o teste de subgrupo do estágio só derruba por SIGABRT (o emissor lê um id de lane indefinido), e o executor não conta
sinal; a precondição continua coberta pelo modo 2 do caso de recusa.

**Deixas para o planejador (não feitas).**
1. `ComputePipeline` encadeia o tamanho exigido sem conferir se compute está em `requiredSubgroupSizeStages`
   (preexistente; na AMD e na NVIDIA está). O bit do perfil confere, então o HMMA não depende disso.
2. HMMA em estágio gráfico continua recusado em placa de 64, mesmo onde o estágio pode exigir 32: pediria encadear o
   `subgroup_size_ci` no pipeline gráfico, mudança que toca todos os programas gráficos com warp.
3. As operações de warp fora do HMMA (`UseSubgroupBallotReduction` e afins) continuam olhando só o máximo, como o pedido
   manda.


### Pedido AMD.2 Parecer do diff sobre `84d19a3` (revisor, 2026-11-14)

**Veredito:** `aprovado`. [B] novos abertos: nenhum. Peça AMD.1, `0a69915`/`2f6818d` e ligação no perfil;
relato AMD.1. (Verificado por leitura) só compute recebe o bit de tamanho exigido, depois da capacidade do
estágio; `TensorMulAdd` marca uso de warp, que faz o pipeline encadear a exigência de 32. Estágio sem subgrupo,
shuffle quebrado e SPIR-V antigo continuam recusados. O perfil de 32 continua aceito, sem saída alterada.

- **[D] AMD-D1:** largura garantida não é todas as lanes ativas. A hipótese de warp completo é herdada da função,
  inclusive na NVIDIA; não ampliar este aceite para bloco parcial nem para HMMA em gráficos. As deixas AMD.1
  sobre outros estágios e o chain incondicional fora do HMMA continuam registradas.
- **Fora do diff:** nada crítico novo; recusa de task/mesh na AMD continua fora desta etapa.

**Rodou:** só leitura; 5 casos/448.987 asserções, 2 casos/1.485.992 asserções e 8 mutações do relato conferidos,
sem repetir. **Não rodou:** os harnesses já relatados, driver, MSVC, FE nas duas placas ou A/B.
