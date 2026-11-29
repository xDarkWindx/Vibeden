# Mods recomendados: Fire Emblem: Fortune's Weave, `04007EF01F8AE000`

Dados, não código (`AGENTS.md` 4: ajuste por título só como perfil que o jogador vê, liga e desliga). Valem para o
build `DB93B0125F4850601D61C3EDDE012F8EB2ECFE77` (jogo 1.1.0) do módulo `main` (o log diz o build em `HasNSOPatch`).

Instalar: copie a pasta `60 FPS` para `<LoadDir>\04007EF01F8AE000\`, onde `LoadDir` é o que o log imprime em
`LogSettings: LoadDir:` (na máquina do usuário é `E:\EmuRoms\Emuladores\eden-fefw\user\load`). Ela aparece em Add-Ons;
desmarcar desliga o patch e o cheat juntos, na próxima abertura do jogo.

| Mod | O que faz | Origem |
| --- | --- | --- |
| `60 FPS` | o jogo passa a simular e apresentar a 60 quadros por segundo; cerca de 50 contadores por quadro (cursor do mapa, menus, física, tecido, texto) mantêm a velocidade de 30 FPS | `TheSneakyBadger/FEFW-Stable-with-60-FPS-Patch`, `source-v1.7.6.14` (`d7dd85d`): `fefw_60fps_patch.h` (o IPS, byte a byte) e `fefw_frame_rate.cpp` (a tabela); o mapa dos contadores veio do cheat de 60 FPS do Jbuck7 |

## Como funciona

- `exefs/<build>.ips`: 57 pontos do jogo desviam para rotinas na sobra da última página de código, e 1 instrução é
  trocada. Cada rotina lê o valor da taxa atual numa tabela em `main + 0x22B3E00` e, **enquanto a tabela está zerada,
  usa o valor do próprio jogo**: só o IPS, sem o cheat, deixa o jogo como é.
- `cheats/<build>.txt`: escreve a tabela para a taxa 60 e o inteiro da taxa em `[main + 0x21E60D8] + 0x1DC`. Só escreve
  quando o valor na memória não é o esperado (cada escrita de cheat tira os núcleos da CPU do código compilado); em
  regime, só lê, 12 vezes por segundo.

## Limite desta forma (taxa fixa)

Na origem, o emulador mede o tempo entre quadros e reescreve a tabela a cada quadro (30 a 60). Aqui a taxa é fixa em
60, porque medir no emulador seria código por jogo. Consequência: **abaixo de 60 FPS o jogo fica em câmera lenta**
na mesma proporção (a 30 FPS reais, metade da velocidade). Serve para medir sem o teto de 30; para jogar numa
cena que não sustenta 60, gere outra taxa:

```
python3 -I make_rate_cheat.py 45 > "60 FPS/cheats/DB93B0125F485060.txt"
```

Vale de 31 a 60. A velocidade do jogo é `FPS real / taxa`.

## O que conferir no log

- `Applying IPS patch from mod "60 FPS"` na carga do `main`.
- `Native present swap interval 1` depois dos logotipos (sem o mod, passa a `2`). Com taxa abaixo de 60, se o
  intervalo é 1 é hipótese (a origem diz que o jogo calcula `60 / taxa`); o log decide.

## O que foi conferido na nuvem, e o que não

- O IPS é o da origem (2.715 bytes, 59 registros); os 57 desvios caem dentro da área das rotinas.
- A tabela do script é igual à das fórmulas da origem compiladas em C++, nas taxas 31 a 60, 21 posições cada.
- O cheat passou pela VM de cheats do emulador (`dmnt_cheat_vm.cpp`) contra uma memória simulada: 21 escritas na
  primeira passada, 1 quando o ponteiro existe, 0 em regime, e reescreve quando o jogo devolve 30.
- **Não rodou no jogo.** Ao comparar partidas, os mods ligados têm de ser os mesmos nos dois lados; partida com este
  mod não se compara com partida sem ele.
