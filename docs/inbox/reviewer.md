# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: segundos deltas de PD2-E4 (`draw-path-plan.md` 29.9), pelo fechamento de 29.10, um commit por bloqueio:
  B2 `e281c588`, B1 `6f095088` (depende do B2), B3 `90820bd3`, B5 `52ccd8dc`.
  A forma mudou: regra estrutural por item e saída grossa (emprestar ou alcançar, contado) nos casos raros, em vez
  de fechar caminho por caminho. Se achar outro caminho da mesma família, diga se a regra não o cobre ou se é uso
  novo fora dela. Deixas contadas e o alarme que tem de dar 0 estão em `plan.md` 4.
Já rodou, não repetir: a linha de `e281c588`..`52ccd8dc` em `history/validation-log.md`.
Não rodou: build MSVC e jogo. A partida com `render_thread=on` segue pedida ao usuário (`performance-roadmap.md` 6).
Resposta: modelo 4.4 de `docs/handoff-template.md`; a resposta é o commit do parecer.
```
