# Índice das partidas guardadas em `docs/logs`

Gerado por `python3 -I tools/logs-index/logs_index.py`; **não edite à mão**. Uma linha por partida. O que cada
rodada é e onde foi analisada está na tabela de `README.md`; aqui ficam os dados para achar uma partida.

- **Quadros, FPS mediano, quedas e `1% low` são do CSV inteiro, telas de carga incluídas**: servem para localizar
  a partida, não como medida. A medida é a do `tools/perf-report` na janela da cena, citada no doc da análise.
- "Fora do padrão" são as configurações vigiadas pelo `perf_report` que a partida tinha diferentes do padrão.
- `sha256` é do `.txt.gz` (oito primeiros dígitos).
- Total guardado: 13034 KiB em 19 pastas, 40 partidas.

- Ordem: por jogo, da partida mais nova para a mais velha. "Analisada em" é a seção que diz o que a partida
  mostrou (copiada da linha da pasta no `README.md`).

| Jogo | Pasta | Partida | Commit | Perfil e variáveis | Fora do padrão | Log (s) | Quadros | FPS mediano | >40 ms/min | `1% low` | Draws falhados | Recusas de shader | Analisada em | `sha256` | KiB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Bananza | `2026-11-13-b4-c5ab548` | `212759` | `c5ab548` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 108 | 4359 | 60.0 | 45 | 5.1 (43) | 0 | 0 | `native-shader-gaps.md` S15.58 | `4e370f99` | 209 |
| Bananza | `2026-11-12-s13d-shaders-d89f3c5` | `064330` | `d89f3c5` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 139 | 2924 | 60.0 | 289 | 5.0 (29) | 22 | 22 | `native-shader-gaps.md` S13.46 | `4be038e2` | 170 |
| Bananza | `2026-11-12-noite-23e3908` | `172143` | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 91 | 2880 | 60.0 | 62 | 6.9 (28) | 0 | 0 | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `ab57e54e` | 142 |
| FE | `2026-11-13-mesh-dump-34b0d3c` | `224210` | `fc713ed` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 142 | 2347 | 30.0 | 406 | 1.2 (23) | 0 | 0 | `native-shader-gaps.md` S15.66 | `d7718d52` | 168 |
| FE | `2026-11-11-passo3-f2c2daf` | `053719` | `f2c2daf` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 143 | 2210 | 30.0 | 365 | 2.3 (22) | 0 | 0 | `gpu-contract-inventory.md` 7.5.52 | `257f88e5` | 92 |
| FE | `2026-11-11-p1-clock-2258780` | `215807` | `2258780` | `Main` `nativetime`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=native_gpu_time=legacy-ticks` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 57 | 563 | 24.5 | 597 | 1.2 (5) | 0 | 0 | `gpu-contract-inventory.md` 7.10.33 | `9d034d42` | 49 |
| FE | `2026-11-11-p1-clock-2258780` | `213924` | `2258780` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 98 | 1136 | 25.7 | 595 | 2.0 (11) | 0 | 0 | `gpu-contract-inventory.md` 7.10.33 | `c008d4bd` | 97 |
| FE | `2026-11-11-fe-ab-42b3a6b` | `213659` | `8dc7044` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 72 | 785 | 20.4 | 752 | 1.4 (7) | 0 | 0 | `perf-ledger.md` 2 (FE) | `7fbc7463` | 39 |
| FE | `2026-11-11-fe-ab-42b3a6b` | `213538` | `42b3a6b` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 76 | 877 | 20.1 | 800 | 1.6 (8) | 0 | 0 | `perf-ledger.md` 2 (FE) | `c014b05e` | 43 |
| FE | `2026-11-10-pai-alcance-8dc7044` | `091731` | `8dc7044` | `Main` `ext0`: `EDEN_BACK_THREAD_STATS=1; EDEN_NATIVE_SSBO_MARK_EXTENT=0` | — | 77 | 887 | 19.9 | 799 | 1.6 (8) | 0 | 0 | `gpu-contract-inventory.md` 7.9.34 e 7.5.26; `ocarina-plan.md` O0.21 | `91606ebf` | 43 |
| FE | `2026-11-10-pai-alcance-8dc7044` | `091337` | `c95aa82` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 73 | 1017 | 21.1 | 864 | 1.9 (10) | 0 | 0 | `gpu-contract-inventory.md` 7.9.34 e 7.5.26; `ocarina-plan.md` O0.21 | `f4ef40ab` | 60 |
| FE | `2026-11-10-pai-alcance-8dc7044` | `091218` | `8dc7044` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 73 | 912 | 20.6 | 799 | 1.7 (9) | 0 | 0 | `gpu-contract-inventory.md` 7.9.34 e 7.5.26; `ocarina-plan.md` O0.21 | `956044ea` | 42 |
| Ocarina | `2026-11-13-noite-e05e3f1` | `075604` | `8a93fa6` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 91 | 2378 | 30.8 | 240 | 4.0 (23) | 0 | 0 | `native-shader-gaps.md` S15.72, S15.73 | `5c0568e3` | 164 |
| Ocarina | `2026-11-13-noite-e05e3f1` | `073647` | `e05e3f1` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 115 | 2746 | 31.8 | 258 | 4.1 (27) | 0 | 0 | `native-shader-gaps.md` S15.72, S15.73 | `74f88155` | 191 |
| Ocarina | `2026-11-13-mesh-dump-34b0d3c` | `224839` | `34b0d3c` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 185 | 3712 | 28.8 | 592 | 2.1 (37) | 36 | 36 | `native-shader-gaps.md` S15.66 | `0e870c77` | 304 |
| Ocarina | `2026-11-13-feixes-fc713ed` | `223636` | `fc713ed` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 190 | 4340 | 26.7 | 510 | 1.2 (43) | 46 | 44 | `native-shader-gaps.md` S15.64 | `83c40754` | 316 |
| Ocarina | `2026-11-13-dev-1b3b73b` | `212152` | `1b3b73b` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 356 | 7040 | 30.2 | 345 | 0.7 (70) | 0 | 0 | `native-shader-gaps.md` S16.34 | `7e64fb61` | 575 |
| Ocarina | `2026-11-13-branch-1c0ce82` | `165754` | `1c0ce82` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 123 | 3454 | 31.4 | 361 | 4.2 (34) | 0 | 0 | `native-shader-gaps.md` S16.25 | `106ac075` | 242 |
| Ocarina | `2026-11-13-b4-c5ab548` | `212449` | `c5ab548` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 328 | 5259 | 32.7 | 407 | 2.6 (52) | 80 | 89 | `native-shader-gaps.md` S15.58 | `1e31e9aa` | 399 |
| Ocarina | `2026-11-13-b4-c5ab548` | `202015` | `8e5cd7c` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 140 | 3286 | 32.3 | 415 | 1.4 (32) | 61 | 79 | `native-shader-gaps.md` S15.58 | `3f581edf` | 280 |
| Ocarina | `2026-11-12-saida-cabana-23e3908` | `084755` | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 115 | 3023 | 29.6 | 404 | 3.6 (30) | 122 | 87 | `perf-ledger.md` 2, "Parado na saída da cabana" | `813c66dd` | 204 |
| Ocarina | `2026-11-12-s13d-shaders-d89f3c5` | `063707` | `d89f3c5` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 115 | 3405 | 41.5 | 227 | 2.8 (34) | 91 | 87 | `native-shader-gaps.md` S13.46 | `7cc69adc` | 224 |
| Ocarina | `2026-11-12-porta-0edacc7` | `180931` | `0edacc7` | `Main` `noshader`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=barrier_noop_fallback=off,texture_handle_float_arm=refuse` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 73 | 2081 | 43.2 | 181 | 3.7 (20) | 81 | 78 | `native-shader-gaps.md` S15.47; `ocarina-walk-design.md` 37; `perf-ledger.md` 2, "Porta da cabana em `0edacc7`" | `7b288862` | 152 |
| Ocarina | `2026-11-12-porta-0edacc7` | `180606` | `0edacc7` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 81 | 2206 | 38.3 | 245 | 4.0 (22) | 53 | 77 | `native-shader-gaps.md` S15.47; `ocarina-walk-design.md` 37; `perf-ledger.md` 2, "Porta da cabana em `0edacc7`" | `abccff61` | 158 |
| Ocarina | `2026-11-12-porta-0edacc7` | `180438` | `0edacc7` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 86 | 2240 | 54.5 | 401 | 3.6 (22) | 44 | 73 | `native-shader-gaps.md` S15.47; `ocarina-walk-design.md` 37; `perf-ledger.md` 2, "Porta da cabana em `0edacc7`" | `b973c371` | 162 |
| Ocarina | `2026-11-12-noite-23e3908` | `171936` | `23e3908` | `Main` `play` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 118 | — | — | — | — | 109 | 86 | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `1adef4a5` | 71 |
| Ocarina | `2026-11-12-noite-23e3908` | `171710` | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 76 | 2275 | 35.0 | 164 | 3.9 (22) | 86 | 80 | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `534a3dc1` | 150 |
| Ocarina | `2026-11-12-bind-23e3908` | `083604` | `23e3908` | `Main` `bind`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=buffer_table_depth_on_color=bind` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 72 | 1938 | 59.9 | 412 | 3.1 (19) | 53 | 70 | `native-shader-gaps.md` S13.49 | `b9179303` | 135 |
| Ocarina | `2026-11-11-passo3-f2c2daf` | `053437` | `f2c2daf` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 141 | 3565 | 46.4 | 317 | 1.5 (35) | 112 | 107 | `gpu-contract-inventory.md` 7.5.52 | `e0ff5937` | 186 |
| Ocarina | `2026-11-11-p1-clock-2258780` | `220259` | `2258780` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 113 | 2668 | 46.4 | 329 | 4.0 (26) | 75 | 93 | `gpu-contract-inventory.md` 7.10.33 | `b9bb1250` | 171 |
| Ocarina | `2026-11-11-p1-clock-2258780` | `220051` | `2258780` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 105 | 3491 | 47.3 | 258 | 4.7 (34) | 93 | 108 | `gpu-contract-inventory.md` 7.10.33 | `de50a8b2` | 204 |
| Ocarina | `2026-11-11-ocarina-s13c-42b3a6b` | `211430` | `42b3a6b` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 139 | 2554 | 29.0 | 552 | 1.0 (25) | 88 | 93 | `native-shader-gaps.md` S13.32; `gpu-contract-inventory.md` 7.5.45 | `fd983258` | 130 |
| Ocarina | `2026-11-11-711-passo1-c572460` | `180404` | `c572460` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 78 | 2538 | 54.3 | 342 | 4.3 (25) | 65 | 88 | `gpu-contract-inventory.md` 7.11.15; perfil: `perf-ledger.md` 2, "Perfil de CPU só andando" | `b5aee736` | 141 |
| Ocarina | `2026-11-11-711-passo1-c572460` | `175552` | `c572460` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 105 | 2972 | 51.6 | 301 | 4.5 (29) | 90 | 94 | `gpu-contract-inventory.md` 7.11.15; perfil: `perf-ledger.md` 2, "Perfil de CPU só andando" | `eea597d7` | 166 |
| Ocarina | `2026-11-11-710-passo2-4ef53cd` | `083706` | `4ef53cd` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 96 | 2209 | 59.7 | 352 | 3.0 (22) | 54 | 81 | `gpu-contract-inventory.md` 7.10.22 e 7.10.24 | `af65464e` | 137 |
| Ocarina | `2026-11-11-710-passo2-4ef53cd` | `082639` | `4ef53cd` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 111 | 2900 | 41.8 | 201 | 1.4 (29) | 62 | 92 | `gpu-contract-inventory.md` 7.10.22 e 7.10.24 | `44a69f29` | 170 |
| Ocarina | `2026-11-11-710-keep-e96dfaa` | `192139` | `e96dfaa` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 81 | 2669 | 51.8 | 242 | 4.2 (26) | 70 | 92 | `gpu-contract-inventory.md` 7.10.30; capturas: `handoff-planner.md` 6 ("Ocarina sem sombras") e `native-shader-gaps.md` S13.39 | `6c20235d` | 148 |
| Ocarina | `2026-11-11-710-keep-e96dfaa` | `191910` | `e96dfaa` | `Main` `keep`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=contained_images=keep` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 81 | 2581 | 52.4 | 258 | 4.2 (25) | 65 | 90 | `gpu-contract-inventory.md` 7.10.30; capturas: `handoff-planner.md` 6 ("Ocarina sem sombras") e `native-shader-gaps.md` S13.39 | `16d870a2` | 144 |
| Ocarina | `2026-11-10-pai-alcance-8dc7044` | `092024` | `8dc7044` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 154 | 2580 | 28.0 | 483 | 1.8 (25) | 376 | 93 | `gpu-contract-inventory.md` 7.9.34 e 7.5.26; `ocarina-plan.md` O0.21 | `d5fd8a37` | 150 |
| Pokopia | `2026-11-12-noite-23e3908` | `172427` | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 105 | 5017 | 60.0 | 30 | 4.1 (50) | 0 | 0 | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `aad3f3cf` | 190 |

## Perfis de CPU

Saídas de `tools/diagsession-json` guardadas com a partida de que são (o nome do arquivo leva o da partida).
O que o perfil traz e não traz (espera não aparece; pilhas pelo JIT perdem os chamadores) está no `README.md`
daquela ferramenta. "Threads" são as quatro que mais usaram CPU, em % do processo.

| Pasta | Perfil | Processo | Duração (s) | Amostras | Núcleos ocupados | PDB casado | Threads | Analisada em | `sha256` | KiB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `2026-11-12-saida-cabana-23e3908` | `perfil-cpu-20261112-084755_Main_base_23e3908_ocarina.json.gz` | vibeden.exe | 10.5 | 67184 | 6.4 | sim | CPUCore_0 15%, GPUBack 13%, CPUCore_4 13%, CPUCore_5 12% | `perf-ledger.md` 2, "Parado na saída da cabana" | `b256aa88` | 49 |
| `2026-11-12-noite-23e3908` | `perfil-cpu-20261112-171936_Main_play_23e3908_ocarina.json.gz` | vibeden.exe | 13.9 | 91691 | 6.6 | sim | CPUCore_0 14%, GPUBack 13%, CPUCore_5 12%, CPUCore_4 12% | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `0648546c` | 48 |
| `2026-11-11-711-passo1-c572460` | `perfil-cpu-20261111-181030_Main_base_c572460_ocarina.json.gz` | vibeden.exe | 14.7 | 87701 | 6.0 | sim | CPUCore_0 15%, GPUBack 14%, CPUCore_5 13%, CPUCore_4 12% | `gpu-contract-inventory.md` 7.11.15; perfil: `perf-ledger.md` 2, "Perfil de CPU só andando" | `acf939eb` | 51 |
| `2026-11-11-710-passo2-4ef53cd` | `perfil-cpu-20261111-082639_Main_base_4ef53cd_bc3.json.gz` | vibeden.exe | 26.5 | 165206 | 6.2 | sim | CPUCore_0 13%, CPUCore_5 11%, CPUCore_4 10%, GPUBack 10% | `gpu-contract-inventory.md` 7.10.22 e 7.10.24 | `9344d45a` | 54 |

## Anexos

Capturas de tela e outras evidências que acompanham uma rodada (`anexo-<o quê>.<ext>`). O que cada um mostra
está na linha da pasta no `README.md`.

| Pasta | Anexo | Tipo | Analisada em | `sha256` | KiB |
| --- | --- | --- | --- | --- | --- |
| `2026-11-14-dev-e80b389d` | `anexo-sombra-pisca-escuro-e80b389d.webp` | webp | `native-shader-gaps.md` S16.35 | `44c9d216` | 108 |
| `2026-11-14-dev-e80b389d` | `anexo-sombra-pisca-claro-e80b389d.webp` | webp | `native-shader-gaps.md` S16.35 | `c7548583` | 108 |
| `2026-11-13-noite-e05e3f1` | `anexo-cabana-e05e3f1.jpg` | jpg | `native-shader-gaps.md` S15.72, S15.73 | `22f46067` | 172 |
| `2026-11-13-noite-e05e3f1` | `anexo-cabana-cache-apagado-2fd0127.jpg` | jpg | `native-shader-gaps.md` S15.72, S15.73 | `0ffaffb9` | 204 |
| `2026-11-13-janela-zero-6f846c6` | `anexo-cabana-janela-zero-6f846c6.jpg` | jpg | `native-shader-gaps.md` S15.71 | `d95b4458` | 169 |
| `2026-11-13-fritchii-undef-zero` | `anexo-cabana-fritchii-v5.8.4-undef-zero-0.jpg` | jpg | `native-shader-gaps.md` S15.71 | `31228070` | 211 |
| `2026-11-13-feixes-fc713ed` | `anexo-feixes-2.jpg` | jpg | `native-shader-gaps.md` S15.64 | `9f9e0298` | 134 |
| `2026-11-13-feixes-fc713ed` | `anexo-feixes-1.jpg` | jpg | `native-shader-gaps.md` S15.64 | `0dcea246` | 151 |
| `2026-11-13-fe-amd-daa290cd` | `anexo-eden-log-fe-rx9070xt-daa290cd.txt.gz` | gz | `hmma-design.md`, nota de 2026-11-13 | `d0876eac` | 64 |
| `2026-11-13-dev-daa290cd` | `anexo-cabana-daa290cd.webp` | webp | `windows-pending.md` (linha da porta); `handoff-planner.md` 1 | `687a9533` | 205 |
| `2026-11-13-cunha-fora-2a4a2cf` | `anexo-cunha-varanda.jpg` | jpg | `native-shader-gaps.md` S15.67 | `6ffa802f` | 171 |
| `2026-11-13-bisseccao-a95602c` | `anexo-cabana-b3a2244.jpg` | jpg | `native-shader-gaps.md` S15.71 | `8983dcc5` | 486 |
| `2026-11-13-bisseccao-a95602c` | `anexo-cabana-a95602c.jpg` | jpg | `native-shader-gaps.md` S15.71 | `04e45dc2` | 448 |
| `2026-11-12-porta-0edacc7` | `anexo-porta-vibeden-0edacc7.jpg` | jpg | `native-shader-gaps.md` S15.47; `ocarina-walk-design.md` 37; `perf-ledger.md` 2, "Porta da cabana em `0edacc7`" | `1c826c3e` | 220 |
| `2026-11-12-porta-0edacc7` | `anexo-porta-fritchii-v5.8.4.jpg` | jpg | `native-shader-gaps.md` S15.47; `ocarina-walk-design.md` 37; `perf-ledger.md` 2, "Porta da cabana em `0edacc7`" | `86739479` | 218 |
| `2026-11-12-porta-0edacc7` | `anexo-porta-fritchii-v5.8.4-no-mesh.jpg` | jpg | `native-shader-gaps.md` S15.47; `ocarina-walk-design.md` 37; `perf-ledger.md` 2, "Porta da cabana em `0edacc7`" | `2472b4af` | 194 |
| `2026-11-12-porta-0edacc7` | `anexo-fritchii-v5.8.4-no-mesh-porta.txt.gz` | gz | `native-shader-gaps.md` S15.47; `ocarina-walk-design.md` 37; `perf-ledger.md` 2, "Porta da cabana em `0edacc7`" | `11bc3592` | 70 |
| `2026-11-12-noite-23e3908` | `anexo-fritchii-v5.8.4-no-mesh.txt.gz` | gz | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `4ad6a70e` | 65 |
| `2026-11-12-noite-23e3908` | `anexo-fritchii-v5.8.4-gpu-profile.txt.gz` | gz | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `b3a04afe` | 77 |
| `2026-11-12-noite-23e3908` | `anexo-bananza-caverna-23e3908.jpg` | jpg | `perf-ledger.md` 2, "Noite de 2026-11-12" e "Bananza e Pokopia" | `5e8a9a33` | 235 |
| `2026-11-11-710-keep-e96dfaa` | `anexo-cabana-vibeden-e96dfaa.jpg` | jpg | `gpu-contract-inventory.md` 7.10.30; capturas: `handoff-planner.md` 6 ("Ocarina sem sombras") e `native-shader-gaps.md` S13.39 | `a9512e6d` | 188 |
| `2026-11-11-710-keep-e96dfaa` | `anexo-cabana-fritchii-v5.7.jpg` | jpg | `gpu-contract-inventory.md` 7.10.30; capturas: `handoff-planner.md` 6 ("Ocarina sem sombras") e `native-shader-gaps.md` S13.39 | `bc1043cb` | 188 |
