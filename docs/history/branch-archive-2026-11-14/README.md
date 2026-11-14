# Auditoria das branches do remoto antes da limpeza (planejador, 2026-11-14)

Pedido do usuário: ficar só com `speed`, `dev`, `main` e `tempo`, sem perder nada de útil. Cada outra branch do remoto
foi conferida commit a commit contra essas quatro (`git rev-list <branch> --not origin/dev origin/main origin/speed
origin/tempo`, com `origin/dev` em `c6fb0b19`, `origin/speed` em `15b0323c`, `origin/tempo` em `66a3c9d2`, `origin/main`
em `8c35f3ff`). Grau: verificado por comando; os comandos estão no histórico da sessão e se repetem com as pontas abaixo.

| Branch (ponta) | Commits fora das quatro | Veredito |
| --- | --- | --- |
| `amd-hmma` (`0fcbd3bd`), `ccr-02a102a7-5lg3ak` (`90c3baeb`), `ccr-1fea1a2a-3rl78k` (`624ffefe`), `ccr-3350af24-h6mkww` (`ada0dbd9`), `ccr-35f7c9ab-sn7ukl` (`378357c2`), `ccr-4b62d2c7-ufp7ag` (`58bb405b`), `ccr-668a40cc-e351z8` (`2b12b5bf`), `ccr-9331b4b7-4rw8bc` (`ee08f263`), `ccr-ab7e322e-dg0l6x` (`bfce3494`), `ccr-cdf2eae4-cmr7wh` (`faa65fbf`), `ccr-d58d78f2-04ml49` (`62ce93b5`), `ccr-d9911aad-3li5yb` (`d2bcf667`), `ccr-ea01e316-c8xbhn` (`ac398a12`), `claude/quirky-pasteur-63hbxx` (`26b96e3f`), `claude/trusting-goodall-dbyg25` (`7f511814`) | 0 em todas | a ponta de cada uma é ancestral do `dev` (e de `speed` e `tempo`): **pode apagar** |
| `refactor-lowering` (`1c0ce822`) | 51 | histórico de antes dos rebases. 46 têm patch equivalente no `dev` (`git cherry`); os outros 5 (`a3fb8a73`, `31d1c78c`, `72293ddb`, `821d261b`, `b365ba59`) têm no `dev` o commit de mesmo assunto sobre os mesmos arquivos (`a062f145`, `e5a3d4d3`, `1eb2575a`, `c5bfbf05`, `6ade2c82`), e as 71 linhas que diferem são formas antigas que o `dev` substituiu (a tabela de políticas com 8 entradas em vez de 9, a lista curta de opcodes da proteção de registradores); nenhum arquivo existe só nela: **pode apagar**. A linha de trabalho com esse nome continua na `speed` |
| `tempo-o018` (`a61bedaa`) | 2 | braços P e G do experimento O0.18.1 (interpolação centroide; 15 linhas em `emit_spirv_context_get_set.cpp`), de 2026-11-09. O experimento e o resultado estão em `ocarina-plan.md` O0.18.1 a O0.18.4 e em `validation-log.md`. Os dois patches estão guardados aqui (`0001`, `0002`): **pode apagar** |
| `tempo-revert-79` (`45dca142`) | 4 | quatro `git revert` de commits que estão no `dev` (o braço "7.9 revertido" do A/B de 2026-11-10; resultado em `validation-log.md` e `history/planner-prompt-2026-11-10.md`). Refaz-se com `git revert`; nada guardado: **pode apagar** |
| `tempo-s15b2b` (`e1358880`) | 1 | protótipo do segundo modo do lowering (S15.16), em `tools/native-lowering-diff/s15b2b-proto/`. A ferramenta de verdade está no `dev` (`modes.sh`, `hash.cpp`, `cfg_cmp.cpp`, `tables.h` da mesma pasta). O patch está guardado aqui (`0003`): **pode apagar** |

Ficam: `dev`, `main`, `speed` (esta linha; era a `refactor-lowering` local) e `tempo` (provisória de `AGENTS.md` 3; hoje
guarda, atrás de commits de merge, pontas antigas desta linha e o braço de A/B `ccbfeedd`).
