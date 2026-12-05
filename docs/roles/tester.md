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

- **Sem instâncias empilhadas:** espere o processo `vibeden` fechar completamente antes de abrir a partida seguinte.
- **Configuração conferida no log:** sempre verificar commit, `[Policy] effective` e as linhas de anúncio de cada
  chave/experimento ligado antes de aceitar uma partida.
- **Cenas e rotas de referência:**

| Jogo | `program_id` | Rota (`tools/debug-server/routes/`) | Sequência de menu e cena esperada |
| --- | --- | --- | --- |
| **Ocarina** | `0400486024DEC000` | `ocarina-under-balcony.json` | 4× `A` após cutscene (~22 s) → Link embaixo da sacada (60 s parado; janela `end-36..end-2`) |
| **FE** (`main (64-bit)`) | `04007EF01F8AE000` | `fe-plaza.json` | 4× `A` após título (`wait_stable` + 1,5 s) → Theodora na praça com minimapa (35–60 s; dizer se com/sem mod `60 FPS`) |
| **Bananza** | `040074A01BF12000` | `bananza-cave.json` | 4× `A` após `until_uptime_s: 30` → DK/macaca na caverna (40 s parado) |
| **Pokopia** (`main (64-bit)`) | `0400A3A01EE4C000` | `pokopia-start.json` | 1× `A` após `until_uptime_s: 45` + `wait_stable` → Ditto na cerca (40 s parado) |

- **Confiabilidade das rotas (como carregar saves sem travar no menu):**
  1. **Dispare `run_route.py` logo após `vibeden.ps1 run -DebugServer`:** o script já tem `--wait-server 180` e pega o
     título/cutscene na hora certa (não espere com `sleep` manual antes de chamá-lo).
  2. **Nunca aperte `A` às cegas no boot ou na compilação de shaders:** espere `wait_stable` + margem de fade-in
     (`sleep_s`). Entre apertos de menu, use `sleep_s` em tempo real (não `frames` fixos, que caem pela metade quando o
     menu roda a 60 FPS). Use `min_ms: 10` no `wait_stable` do título e `min_ms` de gameplay (`22–25` no FE/Ocarina,
     `30` no Bananza) no `wait_stable` da cena, para menu a 60 FPS (`16,7 ms`) não passar por cena.
  3. **Confira o screenshot intermediário e o final (`save: true`):** se parou no menu ou caiu na apresentação do FE
     (`+` sai dela), **não** espere os 40 s — mande o `A` faltante via `debug_mcp.py` e retome com `--from <step>`, ou
     aborte e corrija a espera.
  4. **Valide antes de aceitar:** confira no screenshot a cena certa e no `perf_report.py --summary` se `draws per frame`
     bate (~±1%) e não há `no report above 40000 draws/s`. Apague logs abortados de menu antes de `logs -Push`.
  5. **Encerramento limpo:** após `quit` (`stopped: true`), aguarde ~2 s (`SessionLifecycle state=Stopped`), chame
     `CloseMainWindow()`, espere até 8 s e encerre com `Stop-Process` só se o PID ficar travado sem janela
     (`MainWindowHandle == 0`), garantindo que `vibeden.ps1 run` salve o log/CSV.
- **A/B válido:** braços alternados (`A, B, A, B...`) no mesmo dia e no mesmo perfil (`medio`), descartando a 1ª
  partida de build novo quando compilar shaders.

## 3. O que devolver

- Hash curto impresso por `vibeden.ps1 logs -Push`.
- Tabela por braço: commit/perfil, janela, quadro mediano, `1% low`, `>40 ms/min`, `draws/frame`, `Threads:` / `Back
  thread` / `Render thread` (e contadores específicos pedidos para o item), ruído entre partidas e conferência visual
  quando aplicável.
- Relato entregue na resposta (ou em `docs/tasks/<item>.md` se o pedido vier de lá).
