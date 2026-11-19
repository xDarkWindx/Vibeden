# Pedido em aberto ao codador

Fila organizada em **6 partes independentes** (Partes 3 a 5 entregues: `draw-path-plan.md` 31.1, 32.1 e 34.3) (peça ao codador uma por vez, na ordem; cada uma gera commits pequenos,
compiláveis e prontos para `git bisect`, sempre trazendo a ponta atual do `dev` antes de começar). **Não tocar** na
frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `tools/qt-library-harness/`).

---

## Parte 6 — Relógio `CNTPCT` inline no Dynarmic x86_64 (`JIT-CLOCK`)

```text
Papel: codador. Traga a ponta do `dev`.
Item: JIT-CLOCK, modo inline de guest_counter_read no Dynarmic x86_64 (padrão segue plain).
Classe: localizada, porque adiciona um modo selecionável na política existente sem mudar o padrão nem o contrato do CoreTiming.
Especificação: `draw-path-plan.md` 34.2 (adicionar `inline` em `guest_counter_read=plain|fenced|inline`, padrão continua `plain`; emitir `rdtsc` + conversão linear no backend x86_64 do Dynarmic com fallback explícito e logado se não aplicável; atualizar `docs/env-switches.md`, `policy-harness` e testes da conversão; no relato, apontar por leitura de código por que o Core 0 dispara 6–7M/s de `slow reads` em `cached pages`, sem editar `page_table`).
Não fazer: mudar padrão de `guest_counter_read`, editar `page_table` ou tocar em UI.
Pare: no fim da entrega; ou antes, se a escala/offset do `CoreTiming` não puder ser lida com segurança sem barreira do código JIT.
Resposta: modelo 4.2.
```
