# Pedido em aberto ao revisor

Três diffs entregues em 2026-11-12, numa rodada (um parecer por peça, [B] e [D]). O planejador leu os relatos; não
repetiu harness, mutação nem sonda. **B3 primeiro** (é o que deve trazer as sombras do Ocarina).

1. **S15 B3, handle por `Phi`** (`185ba38` a sonda, `c0ddffb` a política, `11b961f` a heurística; relatos
   `docs/native-shader-gaps.md` S15.23 e S15.26; desenho fechado S15.21 **com a decisão de S15.25**). Contrato, com
   mitigação declarada. O que mais interessa:
   - **escopo que o parecer S15.19 não viu:** a lista fechada ganhou `BindlessImageSampleDrefImplicitLod` depois da
     parada do codador (em 8 dos 11 programas o braço não excluído é o resultado de uma amostra de profundidade). Se
     isso for [B], diga o que fecharia;
   - S15-B2: o texto não alega mais impossibilidade por tipo; o caso T1c (braço com bits de handle válido) fixa o
     comportamento escolhido;
   - o padrão por omissão de `HostTranslateInfo::accept_float_handle_arm` é falso (testes, ferramentas e OpenGL
     continuam recusando; só o Vulkan lê a política);
   - o sal subiu; troca de modo pede cache fora do lugar.
2. **Delta de Walk-B7 e Walk-B8 do D5** (`74c25a1`, `4a18c53`; relato `docs/ocarina-walk-design.md` 35; pedido na
   seção 34). Só os dois bloqueantes.
3. **Alvos de `BRX` da captura** (`5be8dd5`; relato `native-shader-gaps.md` S15.27; pedido em S15.25). Localizada.
   O relato diz que nenhum dos 474 programas distintos do dump muda de tamanho nem de hash do código capturado. O sal
   **não** subiu: decisão do planejador mantida (o caminho padrão não lê esses alvos; só o frontend direto, que é
   experimental e fora do padrão, leria alvos antigos de um cache gravado antes; fica dito em `env-switches.md`? Se
   não estiver, é deixa sua).

Voltou: diff do B2b aprovado como mitigação declarada (S15.28).
