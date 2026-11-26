# Pedido em aberto ao revisor

**`diag_ceiling=early-no-flush`, revisão do diff** (classe: diagnóstico localizado, uma revisão; `f9acaa11..e29dbe75`,
relato em `critical-path-study.md` 10.4). Pré-revisão do planejador: com o modo desligado, `DiagCeiling::Flushes` dá
`list || early`, o mesmo de antes nos dois sítios (`vk_rasterizer.cpp` `DispatchCompute` e `TickFrame`); o envio das
cópias de lista nunca é cortado; `policy-harness` repassado por ele (seleções e contagens passam). Ponto de atenção:
a linha efetiva de políticas ganhou `diag_ceiling` no fim (testes ajustados); nada de jogo rodou ainda.


- **E1:** parecer `10.6` (`39e7d12`) fechado em `docs/critical-path-study.md` `10.7` (incorporados `E1-B1` a `E1-B3`,
  `E1-B5` e `E1-D1`; `E1-B4` fechado pela aposentadoria do perfil `antigo` decidida pelo usuário; parcela sintética de
  testes rebaixada para testes puros na nuvem + bateria Windows conforme `docs/roles/planner.md` 4). Próxima passagem
  do revisor sobre E1 será a **revisão do diff** após a entrega do codador (junto ou após `diag_ceiling`).
- **DS-1:** revisado em `f88febe` (`docs/debug-server.md` §5).

