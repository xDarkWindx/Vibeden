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
- **Ruído esperado do FE:** a praça do FE varia `~1–2 FPS` (`~25–30` draws/quadro) conforme o deslocamento dos NPCs
  entre execuções; sempre comparar junto `draws per frame` e `back busy per draw`.

## 3. Operacional: ambiente Windows e ferramentas

- **Compilador e build:** compilar sempre com MSVC (`vibeden.ps1 build` + `vibeden.ps1 deploy`); `clang-cl.exe` não está
  instalado nesta máquina (`-Clang` indisponível). Existe `-Pgo Generate/Use`, mas nunca misture PGO com build padrão
  numa mesma comparação A/B sem declarar explicitamente.
- **PowerShell 5.1:** sem `&&` nem `||` (encadeie com `;` e cheque `$LASTEXITCODE`); usar `python` (não `python3`) e
  `git grep` em vez de `Select-String -Recurse`.
- **Árvore de build (`E:\GitRepos\Vibeden`):** nunca rodar `git stash` nem `git reset --hard` lá (há diffs locais
  intencionais pré-existentes, como `vk_present_manager.cpp` e scripts auxiliares); sincronize apenas com `git fetch` +
  `git merge --ff-only`.
- **Variáveis de ambiente (`EDEN_*` / `EDEN_POLICY`):** `vibeden.ps1 run` limpa o ambiente externo antes de abrir o
  emulador — passe chaves **sempre dentro de `-Profile`** (`-Profile 'medio EDEN_POLICY=... KEY=VAL'`), conferindo
  depois no log (`[Policy] effective` e linhas de anúncio).
- **GPU ociosa antes de medir:** conferir `nvidia-smi --query-gpu=utilization.gpu,utilization.memory,clocks.gr,power.draw
  --format=csv,noheader` (`utilization.gpu < 10%`). Qualquer outro jogo ou carga gráfica em `P0` invalida a medição.
  Não rodar compilações, WPR ou amostragem (`sample_prof.py`) durante a janela limpa — profiling suspende threads e deve
  ir em rodada separada.
- **Dúvida de hang vs menu:** se uma partida parecer parada ou exceder o tempo esperado, **tire um screenshot via
  servidor de depuração antes de assumir travamento** (com frequência o jogo apenas ficou no menu).
- **Testes automatizados (`tests.exe`):** `vibeden.ps1 tests` executa apenas a tag padrão `[policy-pure]`; ao validar
  mudanças em subsistemas cobertos por outras tags (ex.: `[query-segments]`), execute também o binário
  `build-tests\bin\tests.exe "[<tag>]"` diretamente.

## 4. O que devolver

- Hash curto impresso por `vibeden.ps1 logs -Push`.
- Tabela por braço: commit/perfil, janela, quadro mediano, `1% low`, `>40 ms/min`, `draws/frame`, `Threads:` / `Back
  thread` / `Render thread` (e contadores específicos pedidos para o item), ruído entre partidas e conferência visual
  quando aplicável.
- Relato entregue na resposta (ou em `docs/tasks/<item>.md` se o pedido vier de lá).
