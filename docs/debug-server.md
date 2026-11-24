# Servidor de depuração (agente dirige o jogo)

Servidor dentro do emulador, desligado por padrão, que deixa um agente rodando no PC do usuário perguntar ao jogo em
execução: estado, FPS, tempos de quadro, print do quadro, log ao vivo, memória do convidado e **entrada de controle por
quadro**. Serve para o agente chegar sozinho à cena de medida e repetir o mesmo caminho em cada braço de um A/B.

| Item | Estado | Onde |
| --- | --- | --- |
| DS-1: porte do servidor do Lichii (transporte, ferramentas, injetor de entrada, anel do log, contador de quadros, adaptador MCP) | `entregue` | seção 2 |

## 1. Como usar

1. Rodar o emulador com `EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` (só loopback: `127.0.0.1`, `::1` ou `localhost`;
   `0` escolhe uma porta livre). Opcional: `EDEN_NX2_DEBUG_DIR=<pasta>` para os prints salvos; o padrão é
   `<log>/debug-server`. O log diz `Debug server listening on 127.0.0.1:6545` quando o jogo termina de carregar.
2. Uma chamada pelo shell, com o Python do Windows (no Git Bash, `C:/Python311/python.exe`, não o atalho da loja):

   ```
   python -I tools/debug-server/debug_mcp.py --call '{"method":"status"}'
   python -I tools/debug-server/debug_mcp.py --call '{"method":"screenshot","params":{"height":720}}' --out shot.png
   python -I tools/debug-server/debug_mcp.py --call '{"method":"input_sequence","params":{"steps":[{"buttons":["A"],"frames":5},{"frames":60}]}}'
   ```

   Sem `--call`, o script é um servidor MCP por stdio (registrável no cliente do agente). Ele reconecta quando o jogo
   reinicia.

| Ferramenta | Faz |
| --- | --- |
| `status` | título, ID, build, renderer, pausado, quadros apresentados, FPS numa janela, `EDEN_POLICY` e `EDEN_BACK_THREAD_STATS` da partida |
| `frame_times` | intervalos entre quadros do convidado numa janela de até 60 s: média, p50/p90/p99, máximo, faixas de VSync, engasgos |
| `screenshot` | PNG do próximo quadro apresentado (16:9); `save` grava na pasta de dumps |
| `log_tail`, `log_filter` | linhas do log desde o boot do jogo (anel de 20.000), paginadas por `next`; troca o filtro ao vivo |
| `input`, `input_sequence` | segura botões e analógicos no jogador 1 (ou portátil) por N quadros apresentados, passos seguidos; solta em qualquer saída |
| `speed_limit` | tira ou devolve o limite de velocidade (para passar logos e menus; devolva antes de medir) |
| `read_memory`, `search_memory` | lê até 64 KiB da memória virtual do convidado; procura um padrão de bytes no heap ou no espaço todo |

A entrada é contada em **quadros apresentados**, não em tempo: um quadro lento estica o passo no relógio, não em
quadros, e o mesmo roteiro move a câmera igual em cada partida. Os botões injetados somam com os do usuário; um
analógico injetado substitui o do usuário. Não há save state.

## 2. DS-1: o porte (codador, 2026-11-24)

Origem: `zortos293/lichii`, branch `nx2`, `aa891540` (2026-11-24), `src/core/debugger/nx2_debug_server.*`,
`nx2_debug_tools.*`, `tools/nx2/debug_mcp.py` e os testes. O Lichii venceu o Fritchii (`xFritchx` `main`, `dbd3d09`)
por ter `frame_times` e o transporte mais novo (`AGENTS.md` 4).

**Ficou de fora**, por depender de partes que só o Lichii tem: `capture_frame` e `capture_bundle` (o frame dump e o
pacote de bug), `reject_shaders` (rejeição de shader em tempo de execução), `read_gpu_memory`, `sample`, `trace_*`,
`host_timing` e `render_follower`. O adaptador recusa esses nomes.

**O que difere da referência e por quê:**
- **Quem conta os quadros, sem saber o jogo:** o Lichii conta no `PresentClientBuffer` do vi2 e, se o programa não é
  de Switch 2 (`CurrentProgramIsSwitch2`, que não temos), no compositor. Aqui decide o comportamento: o compositor
  (`hardware_composer.cpp`, buffer novo, visível, fora de overlay) conta até o primeiro present do vi2 do boot
  (`graphics_supervisor.cpp`); daí em diante só o vi2 conta, porque a imagem dele também chega a uma camada e seria
  contada duas vezes. Medido no Ocarina: contando na composição, os intervalos saem presos ao VSync (93% em 33,3 ms,
  6% em 50 ms); por isso o `frame_times` precisa do vi2.
- `status` diz `EDEN_POLICY` e `EDEN_BACK_THREAD_STATS` no lugar dos hashes rejeitados: é o braço que se mede.
- `speed_limit` ganhou entrada no adaptador (no Lichii só o servidor a tinha).
- `HID_JOYSTICK_MAX` passou de `emulated_controller.cpp` para o header, como no Lichii: as ferramentas e o teste a usam.

**Custo** (`AGENTS.md` 5.10): desligado, um `getenv` por boot; sem thread, socket nem anel. Sempre ligado: o contador
de quadros (um incremento e um carimbo de relógio relaxados por quadro apresentado) e uma leitura relaxada por linha
de log (anel com capacidade 0) e uma por leitura de botões e analógicos (sem injetor). Não medido; abaixo do ruído de
uma partida (hipótese). **Interferência quando ligado:** `status` e `frame_times` só esperam; `screenshot` faz o
renderer copiar o próximo quadro, como a tecla de print; `input` toma uma trava por leitura do controle enquanto roda.

**Verificação** (no Windows, build `Release` do MSVC desta árvore, 2026-11-24):
- `tests.exe "[nx2_debug_server]"`: 15 casos, 122 asserções (14 do Lichii, menos os 4 das ferramentas que não vieram,
  mais o da contagem pelo vi2). Mutantes mortos: botões injetados não somados, passo de entrada um quadro longo,
  host fora de loopback aceito, compositor contando depois do vi2. Adaptador: `test_debug_mcp.py`, 16 casos.
- A suíte `tests.exe` não compila inteira no MSVC hoje, sem relação com o porte: `guest_counter_inline.cpp` (API
  antiga), `batch_decoder.cpp` e `hardware_audio_codec.cpp` (`opus.h`), `native_interpolation.cpp`, `native_shader.cpp`,
  `render_view.cpp` e `ring_shortcuts.cpp` (avisos de sinal tratados como erro). Para rodar, esses sete saíram da lista
  só na build local; o resto (`~[.]`): 1.434 casos, 1.430 passam, 3 falham como esperado, 1 falha
  (`CoreTiming[BasicOrder]`, `core_timing.cpp:79`, que falha sozinho em 6 de 10 rodadas: corrida de 100 ns; sem
  comparação com uma build sem o porte, hipótese de que já falhava).
- **Ao vivo no Ocarina, sem o usuário:** boot com `-g`, `status`, `screenshot` (título, menu Load, sacada), `input_sequence`
  com A levou do título ao save e à sacada; `frame_times` de 20 s na sacada, contado no vi2: 33,1 ms de média, p50
  32,8, p99 37,7, máximo 38,4 (perfil `play`; verificação da ferramenta, não medida). Uma rota de quadros fixos
  sozinha não basta: o carregamento também apresenta quadros e o título aceita o A em momentos diferentes; quem
  dirige confere pelo `screenshot` entre os passos.
