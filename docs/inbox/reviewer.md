# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: lote de PD-2, etapas E1 a E3 (`draw-path-plan.md` 29, 29.1, 29.3, 29.4), classe contrato, tudo com padrão desligado:
  E1 `740cdd6f`..`1a67434a`: `buffer_commands` (lado dos buffers por valor; padrão `direct`);
  E2 `6b69ae4a`..`256cc500`: `render_thread` (thread de render, todo draw emprestado; padrão `off`); `6b69ae4a` também
     passa `macro_on_back` a padrão `on` (aprovado em `performance-roadmap.md` 7.6; A/B devido antes do `main`);
  E3 `b99d7706`..`b6678296`: visão de registradores da render, `CatchUpRender` nas entradas, previsão da E4.
Regra que mudou (usuário, 2026-11-18; `ac7d6c94`; `AGENTS.md` 1, 4 e 4.1, `roles/planner.md` 5): relaxado sob política
  vale também para comandos e pode ser padrão sem colateral grave; resíduo teórico, sem caso em jogo, é [D] declarado
  com contador, não [B]. MD-B1 passa a caber nessa regra: diga se falta algo para fechá-lo como deixa declarada.
Fora do pedido: a E4 (em curso, modo relaxado `render_thread=on`; desenho da deixa em 29.4) vem em pedido próprio.
Já rodou, não repetir: as linhas de 2026-11-18 em `history/validation-log.md` (frame-stats ×3 com TSan, policy,
  back-stats, mutantes, msvc-check). O caso do back-stats que falhava (`cases.cpp:1333`) foi consertado em `1404cdc3`.
Resposta: modelo 4.4 de `docs/handoff-template.md`; a resposta é o commit do parecer.
```
