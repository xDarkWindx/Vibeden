# Pedido em aberto ao revisor

**Diff do B2b, segundo modo do lowering** (2026-11-12): `d852da7` (`LDC.U16`), `b3166a9` (seletor do `I2F`),
`dcc1ef5` (política), `92dff5e` (o segundo modo), `d8612a6` (ferramentas); relato `docs/native-shader-gaps.md` S15.24;
desenho fechado S15.22 (com S15.16, S15.18 e as deixas D6 a D9). Uma rodada, [B] e [D]. O que mais interessa:
- o retry só nas duas recusas e a garantia de que programa aceito no primeiro modo não entra no segundo;
- **S15-D9 ficou sem caso** (o executor de warp roda um bloco só); o planejador manteve `on` como padrão no `dev`,
  com a lacuna dita (S15.25). Se isso for [B] para você, diga o que fecharia sem executor novo;
- S15-D8: `on` → `off` com cache quente (o relato diz que o programa baixado em `on` continua valendo);
- S15-D7: o `cfg_cmp` sem o `const_cast`, e as contagens refeitas.

Voltaram: D4 aprovado; D5 bloqueado por Walk-B7 e Walk-B8 (aceitos; delta pedido ao codador, `ocarina-walk-design.md`
34). Para a revisão do diff do B3, quando vier: a lista fechada foi estendida ao resultado da amostra de profundidade
depois da parada do codador (S15.23, S15.25); é escopo que o parecer S15.19 não viu.
