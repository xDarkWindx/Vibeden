# Pedido em aberto ao revisor

**`diag_ceiling=early-no-flush`, revisão do diff** (classe: diagnóstico localizado, uma revisão; `f9acaa11..e29dbe75`,
relato em `critical-path-study.md` 10.4). Pré-revisão do planejador: com o modo desligado, `DiagCeiling::Flushes` dá
`list || early`, o mesmo de antes nos dois sítios (`vk_rasterizer.cpp` `DispatchCompute` e `TickFrame`); o envio das
cópias de lista nunca é cortado; `policy-harness` repassado por ele (seleções e contagens passam). Ponto de atenção:
a linha efetiva de políticas ganhou `diag_ceiling` no fim (testes ajustados); nada de jogo rodou ainda.

**E1 Parte B, poda 45 → 25 políticas, revisão do diff** (contrato; commits até `75269fa0`, relato em
`critical-path-study.md` 10.8). Pré-revisão do planejador: os 21 valores fixados conferidos por script contra os
padrões do registro em `2521e1b2` (todos iguais; `buffer_commands` já era `staged` com `render_thread=on`); os 25 que
ficam com os padrões da base nova e `held_write_answer` com `lock`/`mirror`; `msvc-check` repassado na ponta (87
conferidos, 0 achados). Pontos de atenção: o commit `0ed42434` é grande (consumidores entrelaçados); deixas listadas
em 10.8 (enums e modos que sobraram em headers puros, comentários velhos); nada compilou inteiro fora do `msvc-check`.

- **E1:** parecer `10.6` (`39e7d12`) fechado em `docs/critical-path-study.md` `10.7` (incorporados `E1-B1` a `E1-B3`,
  `E1-B5` e `E1-D1`; `E1-B4` fechado pela aposentadoria do perfil `antigo` decidida pelo usuário; parcela sintética de
  testes rebaixada para testes puros na nuvem + bateria Windows conforme `docs/roles/planner.md` 4). Próxima passagem
  do revisor sobre E1 será a **revisão do diff** após a entrega do codador (junto ou após `diag_ceiling`).
- **DS-1:** revisado em `f88febe` (`docs/debug-server.md` §5).

