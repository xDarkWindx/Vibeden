# Configurações arquivadas

Cópias saneadas do `qt-config.ini` da instalação do usuário (`E:\EmuRoms\Emuladores\Vibeden\user\config\`), para saber com
que opções as rodadas de medida foram feitas e servir de ponto de partida da auditoria das opções
(`settings-audit.md`). **Regra do que entra:** só as seções de comportamento (`Core`, `System`, `Renderer`,
`Debugging`, `Miscellaneous`, `Cpu`, `Audio`, `Services`, `LibraryApplet`, `Data Storage`, `DisabledAddOns`). Ficam de
fora `UI` (caminhos de jogos, arquivos recentes, atalhos), `Controls` e `WebService` (token), e as chaves de número de
série, interface de rede e dispositivo de áudio.

| Arquivo | Recebido | Vale para |
| --- | --- | --- |
| `2026-11-11-qt-config.ini` | 2026-11-11, depois da rodada `083706` (o usuário já tinha voltado `astc_recompression` ao padrão) | as rodadas de 2026-11-07 a 2026-11-11, **menos** `astc_recompression`, que esteve em `Bc3` até a partida `082639` (os logs dizem o valor de cada partida) |

## O que está fora do padrão em `2026-11-11-qt-config.ini`

| Opção | Valor | Padrão? | Observação |
| --- | --- | --- | --- |
| `Renderer/gpu_accuracy` | 0 | não | o log imprime `gpu_accuracy=Low`; nunca medimos os jogos de referência em outro nível |
| `Renderer/use_asynchronous_shaders` | true | não | muda o que um draw faz enquanto o pipeline compila; afeta engasgo e imagem durante a carga |
| `Renderer/sync_memory_operations` | true | não | ver `settings-audit.md` 1 e 6 |
| `Renderer/async_presentation` | true | não | ver `settings-audit.md` 1 e 6 |
| `Renderer/force_max_clock` | true | não | ver `settings-audit.md` 1 e 6 |
| `Renderer/use_vsync` | 0 | não | sem sincronia vertical: o FPS medido não é limitado pela tela |
| `Renderer/scaling_filter` | 5 | não | filtro de saída; não deve afetar a thread da GPU emulada |
| `Renderer/anti_aliasing` | 2 | não | passe de saída a mais |
| `Core/memory_layout_mode` | 4 | não | ver `settings-audit.md` 1 e 6 |
| `Debugging/use_auto_stub` | true | não | serviços não implementados respondem sucesso: pode esconder falha |
| `Miscellaneous/log_filter` | `*:Info xxxKernel.SVC:Tracexxx` | não | a segunda regra é inválida e gera uma linha de erro em todo log |
| `Data Storage` (NAND, SD, load, dump, tas) | `E:/EmuRoms/Emuladores/eden-fefw/user/...` | não | saves, firmware e **mods** vêm da instalação antiga |

A configuração por jogo recebida no mesmo dia (`custom/0400A3A01EE4C000.ini`, Pokopia) tem todas as chaves em
`use_global=true`: não muda nada e não foi arquivada.
