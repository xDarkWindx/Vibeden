# Pedido em aberto ao codador

**Um pedido (planejador, 2026-11-15).** O histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: medida para o custo do consumidor de command lists no Bananza (~10.500 entradas positivas/s).
Classe: localizada (só estatística; nada muda no que o emulador executa).
Especificação: `docs/gpu-produced-data-plan.md` 15.48, item 1: das entradas positivas, quantas começam com `dma_state.method_count` diferente de zero e, delas, quantas são carga de macro do 3D (método >= `MacroRegistersStart`) ou inline do compute (`ComputeInline` não incremental).
Onde contar: `DmaPusher::Step`, no ponto em que a entrada é classificada como positiva; sob `BackStats::Enabled()`; números na linha básica do item, sem mudar o texto existente além de acrescentar.
Teste: o caso de linha no `back-stats-harness` (texto e contagem); mutação que conte todas como "dentro" derruba.
Lembrete: mensagem que toca `src/` começa com `[EMULATOR CODE] `.
Onde trabalhar: branch criado do `dev`. Resposta: relato curto (modelo 4.2) como 15.49, a linha no `validation-log.md`, e o `msvc-check` (também com as macros do Qt).
```
