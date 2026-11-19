# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: fechar o último [B] do lote (PD2-E5): B3 e B4'; contra-revisão de `draw-path-plan.md` 32.6 sobre o seu parecer 32.5 (`12133f4`).
Faixa: código `54dbcfe` (sem mudança desde 32.5); leitura: `vk_rasterizer.cpp` `PlayDraw` (1731), `TryPostDraw` (1384), `TryPostClear`/`TryPostQuery`/`TryPostReset`, `sample_segments.h` `Prepare`, `render_view.h` `SamplesPostBudget`. Classe: contrato.
Pontos a fechar, nesta ordem:
1. B4 de 32.5 afirma que `PlayDraw` não chama `PrepareCounter` e que `Ledger::Begin` lança em R. 32.6 diz que chama (`vk_rasterizer.cpp:1759`) e que `Begin` não lança. Confirme ou refute com `arquivo:linha`; se refutar, diga qual chamada lança.
2. B3: draw postado drena em R sob a mesma condição do clear (anel cheio), e `TryPostDraw` não consulta o contador. Confirme. Diga se o [B] fecha só com `packets > Margin` no clear ou se exige limitar draw também; se há outra leitura, dê-a.
3. B4': relatório e reset reservam `packets`, mas `OnDrawPosted` não o desconta quando o draw sela a cauda. Confirme ou refute.
Saída: um texto final com os [B] que ficam (ids e "fecha quando"), unificando 32.5 e 32.6. Se os dois pareceres continuarem em desacordo, vá ao usuário com os dois lados (`roles/reviewer.md` 2, "Limite").
Entrega: subseção 32.7 em `draw-path-plan.md`, linha em `docs/history/validation-log.md` e `handoff-reviewer.md`; retirar este pedido da caixa. Não repetir testes já relatados em 32.4.
```
