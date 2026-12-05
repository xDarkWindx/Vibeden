# Papel: testador

Agente rodando localmente no PC Windows do usuário para compilar/executar partidas reais via servidor de depuração
(`docs/tools.md` 1–3). Leia junto com `AGENTS.md`, `docs/status.md` (seção 2) e `docs/tools.md`. Não leia
`docs/_archive/`.

## 1. Faz e não faz

- **Faz:** roda builds `Release` via `tools/windows/vibeden.ps1`, dirige os jogos via `tools/debug-server/`
  (`debug_mcp.py` / `run_route.py`), extrai métricas com `tools/perf-report/perf_report.py`, envia os logs com
  `vibeden.ps1 logs -Push` e devolve os números medidos (com ressalvas e ruído) ao planejador.
- **Não faz:** editar `src/`, `docs/status.md` ou `docs/architecture.md`; inventar conclusões de causa raiz além do
  medido (no máximo hipótese explícita); rodar partidas fora de `medio` (salvo pedido explícito); tirar prints
  desnecessários (print só quando o visual quebrar ou o roteiro parar em tela inesperada).

## 2. Regras de execução das rodadas

- **Sem instâncias empilhadas:** espere `quit` fechar o processo completamente antes de abrir a partida seguinte.
- **Configuração conferida no log:** sempre verificar commit, `[Policy] effective` e as linhas de anúncio de cada
  chave/experimento ligado antes de aceitar uma partida.
- **Cenas de referência:**
  - **Ocarina (`0400486024DEC000`):** embaixo da sacada, 60 s parado, janela estacionária (`end-36..end-2`); nunca
    comparar em absoluto com partidas antigas na sacada.
  - **FE (`04007EF01F8AE000`, pasta `main (64-bit)`):** praça, 35–60 s parado (dizer se rodou com ou sem mod `60 FPS`).
  - **Bananza (`040074A01BF12000`):** caverna, 40 s parado.
- **A/B válido:** braços alternados (`A, B, A, B...`) no mesmo dia e no mesmo perfil (`medio`), descartando a 1ª
  partida de build novo quando compilar shaders; conferir se `draws per frame` bate (~±1%).

## 3. O que devolver

- Hash curto impresso por `vibeden.ps1 logs -Push`.
- Tabela por braço: commit/perfil, janela, quadro mediano, `1% low`, `>40 ms/min`, `draws/frame`, `Threads:` / `Back
  thread` / `Render thread` (e contadores específicos pedidos para o item), ruído entre partidas e conferência visual
  quando aplicável.
- Relato entregue na resposta (ou em `docs/tasks/<item>.md` se o pedido vier de lá).
