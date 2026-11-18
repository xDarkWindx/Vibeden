# Mods recomendados: Ocarina of Time (64-bit), `0400486024DEC000`

Dados, não código (`AGENTS.md` 4: ajuste por título só como perfil que o jogador vê, liga e desliga). Valem para o
build `E0F3CCFAF50065AE4EA01EB5AEB13B1A45DA3348` do módulo `main` (o log diz o build em `HasNSOPatch`).

Instalar: copie as duas pastas para `<LoadDir>\0400486024DEC000\`, onde `LoadDir` é o que o log imprime em
`LogSettings: LoadDir:` (na máquina do usuário é `E:\EmuRoms\Emuladores\eden-fefw\user\load`, **não** a pasta `user` da
instalação). Elas aparecem em Add-Ons, e o log passa a ter linhas `IPSwitchCompiler` e `Applying IPSwitch patch`.

| Mod | O que faz | Origem |
| --- | --- | --- |
| `Max Resolution` | o jogo segue o caminho de resolução dinâmica desligada: os alvos de render não mudam de tamanho | Fritchii, `MAX_RESOLUTION_RECORDS` |
| `Texture Pool x2` | dobra o pool inicial do alocador gráfico do jogo; com o Max Resolution, a casa da guarda estoura o pool e o jogo cai | RsMan-Dev, via Lichii `build-341`, `TEXTURE_POOL_RECORDS` |
| `Dynamic FPS by Dark` | o passo do jogo segue o tempo real: velocidade certa com qualquer FPS | Dark (Eglantine Dev), via Fritchii; **uso privado**: sai antes de qualquer publicação, salvo acordo com o autor |

Não testados na nuvem. Ao comparar partidas, os mods ligados têm de ser os mesmos nos dois lados.
