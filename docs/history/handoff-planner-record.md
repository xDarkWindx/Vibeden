# Registro do handoff do planejador

Texto movido de `handoff-planner.md` sem mudar (revisão de rotina de 2026-11-12, Rot-D4: o handoff passava do teto).

## Retirado (as linhas mais antigas da seção 7)

| Conclusão | Por que caiu |
| --- | --- |
| "O custo do 7.9 se resolve na contabilidade e no alcance escrito" | a E1 tirou a contabilidade do perfil e o FPS não mudou; o custo é o alcance, dos dois lados (7.9.14, 7.9.18) |

## Armadilhas (a seção 8 inteira em 2026-11-12)

- **Dump de shader que chega vai para o zip único** (usuário, 2026-11-12; `docs/dumps/README.md`):
  `python3 -I tools/dumps/shader_zip.py add <origem> <zip>` no commit em que é recebido ou usado; nada de zip ao lado.
  Ao encerrar um item de shader (implementado **e** validado no Windows), tirar os programas dele com `drop`, depois de
  conferir que o caso de teste do repositório cobre a forma. Hoje nenhum item de S13 a S15 está `encerrado`: nada saiu.
- **Guardar o log é parte de analisar a rodada** (usuário, 2026-11-12; `AGENTS.md` 2, "Histórico para voltar atrás";
  `docs/logs/README.md`): toda partida que a análise cita vai para `docs/logs/` no commit da análise, com a linha no
  `README.md` de lá, e o commit só sai depois de `python3 -I tools/logs-index/logs_index.py --check` sem `PROBLEM`.
  Não guardar duplicada, irrelevante nem defeituosa. Perfis de CPU e anexos (capturas, outras evidências) entram do
  mesmo jeito, na pasta da rodada; captura de tela **recortada na janela do jogo** antes de guardar. Caso que motivou: a partida do Bananza de `d89f3c5`, citada em
  S13.46 pelas 22 recusas, ficou fora do repositório até a limpeza de 2026-11-12.

- **Antes de concluir a causa de um custo, ache o caminho no código e a regra que recusa.** Em 2026-11-11 o planejador
  atribuiu os envios caros do Ocarina a um caso dos forks sem olhar o contador: o envio era de um alvo criado em clear,
  por outro motivo (`gpu-contract-inventory.md` 7.10.31). O mesmo dia mostrou o caminho certo: ler a mensagem de erro,
  abrir a linha que a gera e a que vem depois (a forma A era recusada por uma regra de tamanho, S13.39).
- **Opção do emulador muda o que o jogo faz.** `GPU Clocks` mudou a criação de imagens em 3,6 vezes (7.10.32); a
  configuração por jogo anulou uma opção global sem aviso (7.11.15). Confira as opções de cada partida no `.info` antes
  de comparar duas.
- **Travada que se repete a cada partida não é shader novo:** é pipeline recusado, que não entra no cache
  (`perf-ledger.md` 2, "P-3 refinado"). `Total Pipeline Count` igual entre partidas é o sinal.

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores; perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1`.
  O `status` (e o menu) avisa quando a cópia difere do script da árvore e quais perfis do exemplo faltam no config local.
- `vibeden.ps1 tests` usa `TestBuildDir` e `TestFilter` do config; um `vibeden.local.psd1` antigo cai nos padrões.
- A primeira partida de uma build nova compila shaders: compare a segunda. No Ocarina, sem o cache de pipelines em disco a
  abertura demora e a queda vem minutos depois.
- `semtitulo` no nome do CSV de quadros: o jogo foi carregado pelo `main`, sem NACP.
- Vários agentes em segundo plano ao mesmo tempo esgotam o limite de uso da conta e morrem sem commit: um de cada vez.
- Para o `msvc-check` instanciar os gabaritos do cache, passar as unidades do Vulkan com `--all-lines -- <arquivos>`.
