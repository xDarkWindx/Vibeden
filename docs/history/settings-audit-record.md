# Registro de `settings-audit.md`

Seções movidas de `docs/settings-audit.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/settings-audit.md -->

## 2. Testes sem build no Ocarina (medido em 2026-11-16, `8294e9bd`; uma captura de cada, ±1 FPS; referência 27 FPS)

| Troca | Resultado | Conclusão |
| --- | --- | --- |
| `use_reactive_flushing` desligado | 20 FPS e imagem estourada | manter ligado. A hipótese de ganho estava errada: o brilho passa a ler dado velho, e as leituras lentas do jogo são um laço de espera (`draw-path-plan.md` 21) |
| `force_max_clock` desligado | 24 FPS | manter ligado: as esperas da placa são caminho crítico |
| `cpu_accuracy` em `Unsafe` | 21 FPS | manter `Auto`; o motivo da queda não foi investigado |
| resolução interna 0,5x | 23 FPS (placa em 70% nos dois) | manter 1x: a cena não é limitada por pixel |

Não testado: modo portátil; `use_speed_limit` desligado. Não vale testar: `gpu_accuracy=High` (desliga a divisão).
As capturas estão em `logs/2026-11-16-piso-8294e9b/`.

