# Índice das partidas guardadas em `docs/logs`

Gerado por `python3 -I tools/logs-index/logs_index.py`; **não edite à mão**. Uma linha por partida. O que cada
rodada é e onde foi analisada está na tabela de `README.md`; aqui ficam os dados para achar uma partida.

- **Quadros, FPS mediano, quedas e `1% low` são do CSV inteiro, telas de carga incluídas**: servem para localizar
  a partida, não como medida. A medida é a do `tools/perf-report` na janela da cena, citada no doc da análise.
- "Fora do padrão" são as configurações vigiadas pelo `perf_report` que a partida tinha diferentes do padrão.
- `sha256` é do `.txt.gz` (oito primeiros dígitos).
- Total guardado: 4497 KiB em 11 pastas, 26 partidas.

- Ordem: por jogo, da partida mais nova para a mais velha. "Analisada em" é a seção que diz o que a partida
  mostrou (copiada da linha da pasta no `README.md`).

| Jogo | Pasta | Partida | Commit | Perfil e variáveis | Fora do padrão | Log (s) | Quadros | FPS mediano | >40 ms/min | `1% low` | Draws falhados | Recusas de shader | Analisada em | `sha256` | KiB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Bananza | `2026-11-25-promocao-d08ba6e` | `134226` | `d08ba6e` | `Main` `medio+pin+combo+ind+sl134+qmdi+idle+nrte`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545; EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,gpu_written_lists=indirect,front_wake=event,acquire_equal=latched,front_release_notes=all,qmd_read=inline,native_acquire_fences=idle,native_read_back=trap-early` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 124 | 4411 | 60.0 | 35 | 8.7 (44) | 0 | 0 | promoção ao `main` | `b3e86474` | 80 |
| Bananza | `2026-11-25-promocao-d08ba6e` | `133632` | `d08ba6e` | `Main` `medio+combo-sl+qmdi`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545; EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect,qmd_read=inline` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 196 | 8357 | 60.0 | 35 | 12.4 (83) | 0 | 0 | promoção ao `main` | `c9e41302` | 110 |
| Bananza | `2026-11-17-estavel-f38d135` | `221413` | `f38d135` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 96 | 3055 | 60.0 | 116 | 6.9 (30) | 0 | 0 | histórico | `a89639be` | 34 |
| Bananza | `2026-11-17-auto-c3a-c2502df` | `070024` | `c2502df` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 91 | 2964 | 60.0 | 248 | 6.4 (29) | 0 | 0 | histórico | `e3706f5b` | 35 |
| Bananza | `2026-11-12-noite-23e3908` | `172143` | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 91 | 2880 | 60.0 | 62 | 6.9 (28) | 0 | 0 | marco | `ab57e54e` | 142 |
| FE | `2026-12-01-lr1-5347b2b` | `154435` | `5347b2b` | `Main` `medio`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 83 | 2127 | 31.2 | 166 | 3.2 (21) | 0 | 0 | histórico | `9bbdd6ce` | 81 |
| FE | `2026-11-29-desserializacao-fb02184` | `171848` | `fb02184` | `Main` `medio`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 76 | 1547 | 30.0 | 132 | 2.5 (15) | 0 | 0 | histórico | `2f1f16a5` | 67 |
| FE | `2026-11-25-promocao-d08ba6e` | `133134` | `d08ba6e` | `Main` `medio+pin+combo+ind+sl134+qmdi+idle+nrte`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545; EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,gpu_written_lists=indirect,front_wake=event,acquire_equal=latched,front_release_notes=all,qmd_read=inline,native_acquire_fences=idle,native_read_back=trap-early` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 101 | 2090 | 26.7 | 538 | 3.1 (20) | 0 | 0 | promoção ao `main` | `0f9a5503` | 77 |
| FE | `2026-11-25-promocao-d08ba6e` | `132915` | `d08ba6e` | `Main` `medio+combo-sl+qmdi`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545; EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect,qmd_read=inline` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 131 | 2976 | 30.0 | 412 | 3.9 (29) | 0 | 0 | promoção ao `main` | `f87c5e93` | 93 |
| FE | `2026-11-17-auto-c3a-c2502df` | `065626` | `c2502df` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 92 | 2043 | 29.6 | 126 | 2.9 (20) | 0 | 0 | histórico | `18227d34` | 36 |
| FE | `2026-11-14-fe-547225b` | `121720` | `c95aa82` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 60 | 979 | 21.4 | 854 | 1.8 (9) | 0 | 0 | âncora | `cb7db569` | 39 |
| FE | `2026-11-14-fe-547225b` | `120613` | `547225b` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 58 | 913 | 21.2 | 830 | 1.8 (9) | 0 | 0 | âncora | `4759d26e` | 25 |
| Mario Tennis Fever | `2026-11-13-dev-6423987` | `221142` | `6423987` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 43 | 2181 | 60.0 | 2 | 51.4 (21) | 0 | 0 | histórico | `04c77473` | 91 |
| Ocarina | `2026-11-29-desserializacao-fb02184` | `164338` | `fb02184` | `Main` `medio`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` | vram_usage_mode=Aggressive, astc_recompression=Bc3, use_asynchronous_shaders=true, gpu_accuracy=Low | 118 | 3514 | 29.9 | 63 | 5.0 (35) | 0 | 0 | histórico | `42714adb` | 139 |
| Ocarina | `2026-11-25-promocao-d08ba6e` | `132328` | `d08ba6e` | `Main` `medio+pin+combo+ind+sl134+qmdi+idle+nrte`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545; EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,gpu_written_lists=indirect,front_wake=event,acquire_equal=latched,front_release_notes=all,qmd_read=inline,native_acquire_fences=idle,native_read_back=trap-early` | vram_usage_mode=Aggressive, astc_recompression=Bc3, use_asynchronous_shaders=true, gpu_accuracy=Low | 131 | 4099 | 48.1 | 110 | 4.5 (40) | 0 | 0 | promoção ao `main` | `29939090` | 132 |
| Ocarina | `2026-11-25-promocao-d08ba6e` | `132114` | `d08ba6e` | `Main` `medio+combo-sl+qmdi`: `EDEN_BACK_THREAD_STATS=2; EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545; EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,front_wake=event,release_landing=fenced,acquire_equal=latched,front_release_notes=all,gpu_written_lists=indirect,qmd_read=inline` | vram_usage_mode=Aggressive, astc_recompression=Bc3, use_asynchronous_shaders=true, gpu_accuracy=Low | 133 | 3830 | 59.9 | 551 | 4.4 (38) | 0 | 0 | promoção ao `main` | `bd199a7c` | 132 |
| Ocarina | `2026-11-21-ab-semana-824fb44` | `105258` | `970b780` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, use_asynchronous_shaders=true, gpu_accuracy=Low | 111 | 2778 | 24.0 | 901 | 4.1 (27) | 0 | 0 | marco | `f0deeb93` | 50 |
| Ocarina | `2026-11-21-ab-semana-824fb44` | `103726` | `824fb44` | `Main` `custom`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=gpu_thread_placement=pin` | vram_usage_mode=Aggressive, astc_recompression=Bc3, use_asynchronous_shaders=true, gpu_accuracy=Low | 86 | 2147 | 26.6 | 880 | 3.5 (21) | 0 | 0 | marco | `edceb9cf` | 61 |
| Ocarina | `2026-11-21-ab-semana-824fb44` | `103534` | `824fb44` | `Main` `custom`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale,gpu_list_reads=verify,geometry_bind_memo=verify` | vram_usage_mode=Aggressive, astc_recompression=Bc3, use_asynchronous_shaders=true, gpu_accuracy=Low | 91 | 2146 | 23.2 | 864 | 3.3 (21) | 0 | 0 | marco | `a192df26` | 67 |
| Ocarina | `2026-11-21-ab-semana-824fb44` | `103343` | `824fb44` | `Main` `custom`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale` | vram_usage_mode=Aggressive, astc_recompression=Bc3, use_asynchronous_shaders=true, gpu_accuracy=Low | 86 | 1970 | 51.3 | 795 | 3.1 (19) | 0 | 0 | marco | `a194d145` | 69 |
| Ocarina | `2026-11-18-e4-on-62ffef9` | `204954` | `62ffef9` | `Main` `custom`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=render_thread=on` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 184 | 3831 | 18.4 | 779 | 4.8 (38) | 0 | 0 | marco | `d38d251c` | 81 |
| Ocarina | `2026-11-17-estavel-f38d135` | `220950` | `f38d135` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 88 | 2076 | 54.7 | 781 | 3.5 (20) | 0 | 0 | histórico | `436c1e00` | 53 |
| Ocarina | `2026-11-13-dev-1b3b73b` | `212152` | `1b3b73b` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 356 | 7040 | 30.2 | 345 | 0.7 (70) | 0 | 0 | marco | `7e64fb61` | 575 |
| Ocarina | `2026-11-12-noite-23e3908` | `171710` | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 76 | 2275 | 35.0 | 164 | 3.9 (22) | 86 | 80 | marco | `534a3dc1` | 150 |
| Pokopia | `2026-11-13-dev-6423987` | `221433` | `6423987` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 115 | 4917 | 60.0 | 44 | 2.9 (49) | 0 | 0 | histórico | `d9cf5431` | 215 |
| Pokopia | `2026-11-12-noite-23e3908` | `172427` | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 105 | 5017 | 60.0 | 30 | 4.1 (50) | 0 | 0 | marco | `aad3f3cf` | 190 |

## Perfis de CPU

Saídas de `tools/diagsession-json` guardadas com a partida de que são (o nome do arquivo leva o da partida).
O que o perfil traz e não traz (espera não aparece; pilhas pelo JIT perdem os chamadores) está no `README.md`
daquela ferramenta. "Threads" são as quatro que mais usaram CPU, em % do processo.

| Pasta | Perfil | Processo | Duração (s) | Amostras | Núcleos ocupados | PDB casado | Threads | Analisada em | `sha256` | KiB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| — | nenhum guardado | | | | | | | | | |

## Anexos

Capturas de tela e outras evidências que acompanham uma rodada (`anexo-<o quê>.<ext>`). O que cada um mostra
está na linha da pasta no `README.md`.

| Pasta | Anexo | Tipo | Analisada em | `sha256` | KiB |
| --- | --- | --- | --- | --- | --- |
| — | nenhum guardado | | | | |
