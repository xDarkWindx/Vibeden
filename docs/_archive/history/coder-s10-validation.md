# S6 e S10 famílias 1–2 — evidência da entrega

Base de trabalho `f313866`. S6 já implementado em `bffb524`; nesta sessão foi conferido, não reimplementado.
IPA `6b10273`; SGXT `2984bc2`. Referência: Eglantine `78743f3`, só leitura, sem importar políticas por jogo/DLSS.
O rebase preservou `1c2160e` e o fechamento documental do 7.9; nenhum arquivo do buffer cache foi editado.

## Corpus e método

Arquivo fornecido nesta rodada: **`dump ocarina.zip`**, 761 entradas, **85** `*_rejected_at_*.bin` extraídos só pelo
basename. SHA-256: `d55946d5f2dbdc6bed83fdb448cbfb6a550db6ee695a1cdbafb727dabc5395b4`.
Não é o corpus histórico de 135 arquivos do S8, que não estava nesta sessão. Não comparar diretamente estes totais
com os antigos nem com os 71 programas/contagens por mensagem do log `f5cb965`.

`tools/native-lowering-diff/run.sh <85 dumps> <Eglantine/src>` antes, após IPA e após SGXT. Mesma configuração do
script: spills ligados no nosso; `tensor=true` na referência. GCC 14.2/C++20, fmt 10.2.1 header-only local;
Catch2 3.7.1/Boost 1.83 locais da sessão anterior. **Aceitação não prova valor nem imagem.**

| Etapa | Nosso aceita | Eglantine aceita | Primeira recusa IPA | Primeira recusa opcode 0x81a |
| --- | --- | --- | --- | --- |
| `f313866` (S6 já presente) | 4/85 | 68/85 | 32 | 20 de 22 opcodes não suportados |
| após IPA | 4/85 | 68/85 | 0 | 23 de 25 opcodes não suportados |
| após SGXT | **22/85** | 68/85 | 0 | 0 (os 2 opcodes restantes são 0xb07) |

A IPA desloca **32** primeiras recusas: 29 para handle uniforme e 3 para opcode não suportado. SGXT desloca **23**:
18 viram aceitos inteiros; os outros cinco passam a parar em shadowing (3), barreira (1), redução global (1).
Os quatro aceitos da base continuam aceitos. A referência recusa 17 por ausência de EXIT capturado, sem mudança entre
as rodadas. Não foi feita captura/execução GPU dos programas completos.

## S6: primeiro, conferir o que já estava entregue

`Native IADD3 shadows registers above the reserve` executado novamente: **1 caso/1280 asserções**.
Mutação numa cópia de `register_pressure.h`, retirando juntos 0x810 e 0x210: **1/1 derrubada por REQUIRE**, controle
0/1, executor 10/10 (42/42). Usado `tools/common/header_mutants.py`, com os mesmos objetos IR reais; script/saídas
ficaram em rascunho (`s10-check-s6.py`). Isso reconfirma a sensibilidade do caso existente, sem duplicar produção/teste.

Sonda contrafactual do driver de diferença na base `f313866`, só retirando esses dois casos numa cópia: aceitação
4/85 nos dois lados; quatro programas avançam com S6:

| Programa (base nativa) | S6 retirado | S6 presente (`f313866`) |
| --- | --- | --- |
| 114ecc8400 | shadowing @1470 | opcode @14b0 |
| 1155c70400 | shadowing @1470 | opcode @14b0 |
| 114dcdb400 | shadowing @14f0 | opcode @1540 |
| 296cac7500 | shadowing @60 | shadowing de **0x827** @190 |

A nova recusa @190 não é o IADD3 do S6; não foi ampliado o pedido para corrigi-la.

## IPA: sem perder centroid depois do lowering

Palavra real principal: `00237326 000000ff 000e1054 000e6200`, `115a4fc900@b90`, atributo 84 → R35.
Os campos da leitura de PositionW de `115a4fc900@8f0` também entram nas variantes. Testes variam center/centroid,
PASS/CONSTANT e imap Constant/ScreenLinear/Perspective; atributo vizinho tem valor diferente.
Varying center=4 e W center=0.5 dão 2; centroid=12 e W centroid=0.25 dão **3**. Ler W no centro depois de mudar só
varying daria **6**, erro capturado pela mutação própria. Campos de amostra/offset/operandos ainda não implementados
continuam recusados.

A referência leva o bit centroid até Maxwell, mas seu frontend, como o nosso antigo, não o consome.
Foi preciso levar a localização como flag de GetAttribute e usar a **mesma** localização para a correção de perspectiva.
O caminho novo só é ativado em ambiente nativo (`HasNativeRegisterCopies`, já usado para identificar nativos em MUFU
etc.); um caso dedicado confere que o IR Maxwell legado fica como antes. Não é regra por jogo.

Backend Vulkan: `OpInterpolateAtCentroid` no varying e em FragCoord.w, capacidade InterpolationFunction, ambos ponteiros
Input float. Inputs Flat são lidos normalmente. sampleRateShading já é feature **mandatória** do dispositivo local;
não foi alterado o contrato de features nem acrescentado recurso entre estágios. Sirit v1.0.5 da versão vendida:
contexto e emissores reais compilados; quatro módulos center/centroid × smooth/flat passaram no **spirv-val Vulkan 1.0**.
Isso valida estrutura SPIR-V, **não executa a interpolação num driver/GPU**.

GLSL: variável inteira no argumento e swizzle no resultado (`interpolateAtCentroid(in_attr13).x`); expressão aceita
pelo glslangValidator 12.0.0 e o SPIR-V resultante pelo spirv-val. Builtins não são interpolants aceitos pelo GLSL:
a tentativa com FragCoord.w falhou no glslang e a entrega **recusa explicitamente** esse caso, em vez de gerar GLSL
inválido ou ler o centro. GLASM também recusa centroid nativo explicitamente. Isto não amplia suporte nativo nesses
backends e não muda Maxwell legado. C++ dos backends GLSL/GLASM e dispatcher SPIR-V conferido por sintaxe.

Valores/front: **4 casos/69 asserções**, incluindo o caso constante antigo. Backend real: **2/539** com gravação dos
quatro módulos para validação (535 sem as quatro asserções de escrita); positivos SPIR-V e positivos/recusas GLSL.
Mutações versionadas em `tools/native-interpolation-harness/mutants.py`: **11/11**, 14 combinações por asserção;
controle 0/4 nos grupos de lowering/IR/frontend, 0/2 nos grupos de backend, executor 10/10 por grupo.

## SGXT: 0x81a

Palavra real assinada: `1416781a 00000001 00000200 000fe400`, `115d82fc00@f20`, R22 = sign-extend do bit baixo de R20.
A forma unsigned usa os campos de `6f7b781a 00000001 00000000 004fc600`, `114ecc8400@14b0` (scheduling normalizado no
caso de valor). BFE na posição zero, sinal do bit 73, count n; só 0–32, sem os modificadores não implementados.
Fontes/destinos acima da reserva usam os dois operandos escalares de RegisterPressure (16 e 24), sem alterar o limite.

Teste: larguras 0/1/2/7/8/16/31/32, valores que expõem sinal e bits descartados, alias, RZ como fonte, spills e
preservação de registradores nativos/emprestados; tamanhos >32, modificadores e destino RZ recusados.
**2 casos/128581 asserções**. `sgxt_mutants.py`: **7/7**, sete combinações por asserção, controle 0/2 e executor 10/10
em cada um de dois grupos. A/B de jogo não executado; não há alegação de custo zero nem de imagem corrigida.

## Mutações: casos exatos

Todas usam o classificador comum; sinais, exceções inesperadas, FAIL(), seleção vazia, build falho e resultado desconhecido
não são kills. Todos os 19 mutantes abaixo compilaram e morreram por CHECK/REQUIRE. Controles 42/42, 10/10 por grupo.

| Mutação | Casos que a derrubam / selecionados | Casos (cada um isolado) |
| --- | --- | --- |
| `s6-shadowing-removed` | 1/1 | `Native IADD3 shadows registers above the reserve` |
| `ipa-centroid-refused` | 2/4 | `Native IPA centroid preserves the varying and reciprocal W sampling location`; `Native IPA location extension leaves legacy Maxwell attribute reads unchanged` |
| `ipa-location-dropped` | 1/4 | `Native IPA centroid preserves the varying and reciprocal W sampling location` |
| `ipa-wrong-attribute` | 3/4 | `Native IPA centroid preserves the varying and reciprocal W sampling location`; `Native IPA location extension leaves legacy Maxwell attribute reads unchanged`; `Native constant interpolation retains attribute and flat input behavior` |
| `ipa-offset-mode-accepted` | 1/4 | `Native IPA keeps offset sample modes and extra operands refused` |
| `ipa-ir-location-dropped` | 1/4 | `Native IPA centroid preserves the varying and reciprocal W sampling location` |
| `ipa-legacy-location-changed` | 1/4 | `Native IPA location extension leaves legacy Maxwell attribute reads unchanged` |
| `ipa-perspective-w-at-center` | 1/4 | `Native IPA centroid preserves the varying and reciprocal W sampling location` |
| `ipa-backend-centroid-load-dropped` | 1/2 | `Native centroid SPIRV preserves generic and reciprocal W locations and flat inputs` |
| `ipa-flat-input-interpolated` | 1/2 | `Native centroid SPIRV preserves generic and reciprocal W locations and flat inputs` |
| `ipa-glsl-centroid-load-dropped` | 1/2 | `Native centroid GLSL samples a varying vector and explicitly refuses builtin locations` |
| `ipa-glsl-builtin-silently-centered` | 1/2 | `Native centroid GLSL samples a varying vector and explicitly refuses builtin locations` |
| `sgxt-not-lowered` | 1/2 | `Native SGXT retains signed low bits unsigned masks aliases and shadow values` |
| `sgxt-signedness-dropped` | 1/2 | `Native SGXT retains signed low bits unsigned masks aliases and shadow values` |
| `sgxt-width-off-by-one` | 1/2 | `Native SGXT retains signed low bits unsigned masks aliases and shadow values` |
| `sgxt-wrong-source` | 1/2 | `Native SGXT retains signed low bits unsigned masks aliases and shadow values` |
| `sgxt-width-guard-dropped` | 1/2 | `Native SGXT keeps unsupported sizes modifiers and zero destinations refused` |
| `sgxt-modifier-guard-dropped` | 1/2 | `Native SGXT keeps unsupported sizes modifiers and zero destinations refused` |
| `sgxt-shadowing-dropped` | 1/2 | `Native SGXT retains signed low bits unsigned masks aliases and shadow values` |

## Regressão inteira e limites

`ir_suite.sh` executado caso a caso, binários imutáveis de cada etapa:

| Etapa | Casos no native_shader.cpp | Passam | Quedas SIGSEGV preexistentes | Mudança em caso antigo |
| --- | --- | --- | --- | --- |
| f313866 | 302 | 297 | 5 | base |
| IPA | 305 | 300 | os mesmos 5 | nenhuma |
| SGXT | 307 | 302 | os mesmos 5 | nenhuma |

Os cinco casos abaixo não foram contados como verdes. O harness parcial omite símbolos de backend/emulador;
continuam pendentes no `tests.exe` completo, sem mascarar a queda nem contar como kill:

- `Native call and return preserve values through the actual shader frontend`.
- `Native reconvergence register names are independent of nesting depth`.
- `Native computed jumps retain table values while mapping code destinations`.
- `Native storage pointer classifications survive shader cache serialization`.
- `Compute ballot reduction retains dynamic predicates and requires a 32-lane subgroup`.

`native-shader-harness/run.sh`: **3/61**, após cada família. Os dois casos backend novos são compilados e executados
separadamente por `native-interpolation-harness/run.sh` (fora do arquivo nativo usado no binário IR parcial).

Nenhum sanitizer novo: delta sem threads/donos novos; foco em valor, emissão real/validação estrutural e regressão
comparativa. Não houve build/link MSVC, compilação Vulkan completa, GPU/driver, jogo, A/B ou Nsight. Não mexeu no
buffer cache, limite 8 MiB/7.9, DLSS, políticas por jogo ou branch tempo. Limites e roteiro Windows estão em S10.1.
