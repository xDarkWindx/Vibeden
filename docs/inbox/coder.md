# Pedido em aberto ao codador

**Um pedido, para uma sessão separada da que está no lowering (planejador, 2026-11-13).** O pedido anterior desta caixa
(o lote de três frentes da madrugada de 2026-11-13) foi atendido ou absorvido; o histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: HMMA por software em placa com subgrupo máximo maior que 32 (FE na AMD).
Classe: localizada, porque uma condição do backend passa a olhar o tamanho de subgrupo exigível; vira contrato se precisar da etapa 2.
Especificação: `docs/hmma-design.md`, seção "Pedido: HMMA por software em placa com subgrupo máximo maior que 32" (e a nota de 2026-11-13 logo acima dela).
Não fazer: a etapa 2; mexer no lowering (`src/shader_recompiler/frontend/ampere/`), em `tools/native-lowering-diff/`, `tools/native-shader-harness/` ou `src/tests/video_core/native_lowering/`; push no `dev`.
Onde trabalhar: branch `amd-hmma`, criado do `dev`; push só nesse branch. O planejador integra.
Pare: no fim da entrega; ou antes, se a placa não puder exigir 32 lanes em compute (aí é a etapa 2, que pede desenho) ou se achar lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2 de `docs/handoff-template.md`, como uma seção nova no fim de `docs/hmma-design.md`, e uma linha no `docs/history/validation-log.md`.
```

Material: o log do FE na RX 9070 XT está em `docs/logs/2026-11-13-fe-amd-daa290cd/`; o perfil da RTX 5060 Ti em
`docs/reference/host-rtx5060ti-610.88/`. O da RX 9070 XT está em `docs/reference/host-rx9070xt-2.0.416/` (a tabela
lado a lado em `docs/reference/README.md`): mínimo de subgrupo 32, compute entre os estágios em que o tamanho pode ser exigido.
