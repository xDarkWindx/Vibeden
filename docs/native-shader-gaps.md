# Lacunas da tradução de shaders nativos (Switch 2 → Maxwell)

Lista viva do que o tradutor (`src/shader_recompiler/frontend/ampere/lower_to_maxwell.h`) rejeita em logs reais.
Uma rejeição de compute pula o dispatch inteiro (`kepler_compute.cpp:192,320`): o efeito some sem erro visível na
imagem. Entra aqui cada padrão novo achado no log, com jogo, cena aproximada, palavras da instrução e contagem.
Correção sempre como regra geral da codificação, com caso em `src/tests/video_core/native_shader.cpp`, nunca por jogo.

## S1. `RED` (0x98e) com ponteiro uniforme e tipo diferente de U32 (aberto, pedido ao codador)

- **Achado (verificado no log, 2026-11-08):** FE, build `738c32d`, zip `vibeden-logs-20261107-235302`, aos 68,9–70,0 s:
  `Native compute shader rejected: Native shader at 0x19a2865000, instruction 0x80: native global reduction mode
  [ff00798e 00000001 0c10e704 000fe200]`, 32 vezes, cada uma com `Native QMD failed: native shader dispatch skipped`.
  Não apareceu nas rodadas anteriores do FE (`vibeden-logs-20261107-232922`), que ficaram paradas no ponto de medida.
- **Onde rejeita (verificado):** `lower_to_maxwell.h:1367-1384`. O caminho de ponteiro uniforme aceita só
  `(words[2] & ~0xff) == 0x0c10e100`; esta instrução tem `0x0c10e700`. A diferença são os bits 73–74 da instrução
  (`0x600` na palavra 2). Operação (bits 87–89) = 0 (ADD); endereço `RZ` com `UR4`; valor em `R1`.
- **Hipótese a confirmar pelo codador:** bits 73–75 são o tipo do `RED`; o valor 3 seria `F32.FTZ.RN` (soma atômica de
  float em memória global, comum em histograma/exposição automática). O emissor Maxwell (`0xebf8...`) hoje não põe o
  campo de tipo (fica U32), e o caminho sem ponteiro uniforme também exige U32 (`& ~0x03800000 == 0x0010e100`).
- **Pedido (classe localizada; para e reporta se a codificação não puder ser confirmada):**
  1. Confirmar a semântica dos bits 73–75 do `RED` Ampere com fonte verificável (tabela do projeto, desmontador,
     outro caso já traduzido) e o campo de tipo do `RED` Maxwell. Sem confirmação, não traduzir: manter a rejeição.
  2. Traduzir os tipos confirmados que o Maxwell suporta, nos dois caminhos (uniforme e registrador), passando o tipo
     ao emissor; manter a rejeição explícita para combinações sem equivalente (por exemplo operação inválida para F32).
  3. Casos em `native_shader.cpp`: a instrução do log (palavras exatas) traduzida para a codificação Maxwell esperada;
     U32 existente inalterado (`:5362`, `:8911`); combinação sem equivalente continua rejeitada. Mutação: ignorar o tipo.
  4. Os testes de `native_shader.cpp` rodam no `tests.exe` (MSVC); se não houver harness na nuvem, compilar ao menos o
     arquivo de teste com Catch2 se o cabeçalho for puro, e declarar o que fica para o Windows.
- **Validação no Windows:** `tests.exe` com o seletor dos casos novos; uma sessão do FE passando pela mesma cena (o
  usuário andou ~70 s depois de carregar) e conferir que a rejeição sumiu e não surgiu outra. Sem A/B (fora do caminho
  quente: tradução uma vez por shader).
