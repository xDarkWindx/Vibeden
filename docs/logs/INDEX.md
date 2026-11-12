# Índice das partidas guardadas em `docs/logs`

Gerado por `python3 -I tools/logs-index/logs_index.py`; **não edite à mão**. Uma linha por partida. O que cada
rodada é e onde foi analisada está na tabela de `README.md`; aqui ficam os dados para achar uma partida.

- **Quadros, FPS mediano, quedas e `1% low` são do CSV inteiro, telas de carga incluídas**: servem para localizar
  a partida, não como medida. A medida é a do `tools/perf-report` na janela da cena, citada no doc da análise.
- "Fora do padrão" são as configurações vigiadas pelo `perf_report` que a partida tinha diferentes do padrão.
- `sha256` é do `.txt.gz` (oito primeiros dígitos).
- Total guardado: 5828 KiB em 17 pastas, 34 partidas.

| Pasta | Partida | Jogo | Commit | Perfil e variáveis | Fora do padrão | Log (s) | Quadros | FPS mediano | >40 ms/min | `1% low` | Draws falhados | Recusas de shader | `sha256` | KiB |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `2026-11-12-saida-cabana-23e3908` | `084755` | Ocarina | `23e3908` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 115 | 3023 | 29.6 | 404 | 3.6 (30) | 122 | 87 | `813c66dd` | 204 |
| `2026-11-12-s13d-shaders-d89f3c5` | `064330` | Bananza | `d89f3c5` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 139 | 2924 | 60.0 | 289 | 5.0 (29) | 22 | 22 | `4be038e2` | 170 |
| `2026-11-12-s13d-shaders-d89f3c5` | `063707` | Ocarina | `d89f3c5` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 115 | 3405 | 41.5 | 227 | 2.8 (34) | 91 | 87 | `7cc69adc` | 224 |
| `2026-11-12-bind-23e3908` | `083604` | Ocarina | `23e3908` | `Main` `bind`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=buffer_table_depth_on_color=bind` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 72 | 1938 | 59.9 | 412 | 3.1 (19) | 53 | 70 | `b9179303` | 135 |
| `2026-11-11-passo3-f2c2daf` | `053719` | FE | `f2c2daf` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 143 | 2210 | 30.0 | 365 | 2.3 (22) | 0 | 0 | `257f88e5` | 92 |
| `2026-11-11-passo3-f2c2daf` | `053437` | Ocarina | `f2c2daf` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 141 | 3565 | 46.4 | 317 | 1.5 (35) | 112 | 107 | `e0ff5937` | 186 |
| `2026-11-11-p8-d0ae8a1` | `062734` | Ocarina | `d0ae8a1` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 150 | 3144 | 41.4 | 291 | 1.7 (31) | 107 | 107 | `343bbb1c` | 184 |
| `2026-11-11-p8-d0ae8a1` | `062123` | FE | `d0ae8a1` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 73 | 863 | 20.8 | 803 | 1.6 (8) | 0 | 0 | `9b72ca23` | 46 |
| `2026-11-11-p8-d0ae8a1` | `062001` | Ocarina | `d0ae8a1` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 120 | 3181 | 45.9 | 295 | 1.5 (31) | 97 | 105 | `00653f60` | 181 |
| `2026-11-11-p1-clock-2258780` | `220259` | Ocarina | `2258780` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 113 | 2668 | 46.4 | 329 | 4.0 (26) | 75 | 93 | `b9bb1250` | 171 |
| `2026-11-11-p1-clock-2258780` | `220051` | Ocarina | `2258780` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 105 | 3491 | 47.3 | 258 | 4.7 (34) | 93 | 108 | `de50a8b2` | 204 |
| `2026-11-11-p1-clock-2258780` | `215807` | FE | `2258780` | `Main` `nativetime`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=native_gpu_time=legacy-ticks` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 57 | 563 | 24.5 | 597 | 1.2 (5) | 0 | 0 | `9d034d42` | 49 |
| `2026-11-11-p1-clock-2258780` | `213924` | FE | `2258780` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 98 | 1136 | 25.7 | 595 | 2.0 (11) | 0 | 0 | `c008d4bd` | 97 |
| `2026-11-11-p0-gpuclock-e96dfaa` | `200155` | Ocarina | `e96dfaa` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 462 | 5007 | 43.1 | 201 | 4.6 (50) | 167 | 145 | `49461277` | 279 |
| `2026-11-11-ocarina-s13c-42b3a6b` | `211430` | Ocarina | `42b3a6b` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 139 | 2554 | 29.0 | 552 | 1.0 (25) | 88 | 93 | `fd983258` | 130 |
| `2026-11-11-fe-ab-42b3a6b` | `213659` | FE | `8dc7044` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 72 | 785 | 20.4 | 752 | 1.4 (7) | 0 | 0 | `7fbc7463` | 39 |
| `2026-11-11-fe-ab-42b3a6b` | `213538` | FE | `42b3a6b` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 76 | 877 | 20.1 | 800 | 1.6 (8) | 0 | 0 | `c014b05e` | 43 |
| `2026-11-11-711-passo1-c572460` | `180404` | Ocarina | `c572460` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 78 | 2538 | 54.3 | 342 | 4.3 (25) | 65 | 88 | `b5aee736` | 141 |
| `2026-11-11-711-passo1-c572460` | `175552` | Ocarina | `c572460` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 105 | 2972 | 51.6 | 301 | 4.5 (29) | 90 | 94 | `eea597d7` | 166 |
| `2026-11-11-710-passo2-4ef53cd` | `083706` | Ocarina | `4ef53cd` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 96 | 2209 | 59.7 | 352 | 3.0 (22) | 54 | 81 | `af65464e` | 137 |
| `2026-11-11-710-passo2-4ef53cd` | `082639` | Ocarina | `4ef53cd` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 111 | 2900 | 41.8 | 201 | 1.4 (29) | 62 | 92 | `44a69f29` | 170 |
| `2026-11-11-710-passo1-50bbb39` | `072249` | Ocarina | `50bbb39` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 95 | 2393 | 53.9 | 243 | 1.2 (23) | 73 | 87 | `2dc70c6a` | 150 |
| `2026-11-11-710-keep-e96dfaa` | `192139` | Ocarina | `e96dfaa` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 81 | 2669 | 51.8 | 242 | 4.2 (26) | 70 | 92 | `6c20235d` | 148 |
| `2026-11-11-710-keep-e96dfaa` | `191910` | Ocarina | `e96dfaa` | `Main` `keep`: `EDEN_BACK_THREAD_STATS=1; EDEN_POLICY=contained_images=keep` | vram_usage_mode=Aggressive, astc_recompression=Bc3, force_max_clock=true, use_asynchronous_shaders=true, gpu_accuracy=Low | 81 | 2581 | 52.4 | 258 | 4.2 (25) | 65 | 90 | `16d870a2` | 144 |
| `2026-11-10-pai-alcance-8dc7044` | `092024` | Ocarina | `8dc7044` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 154 | 2580 | 28.0 | 483 | 1.8 (25) | 376 | 93 | `d5fd8a37` | 150 |
| `2026-11-10-pai-alcance-8dc7044` | `091731` | FE | `8dc7044` | `Main` `ext0`: `EDEN_BACK_THREAD_STATS=1; EDEN_NATIVE_SSBO_MARK_EXTENT=0` | — | 77 | 887 | 19.9 | 799 | 1.6 (8) | 0 | 0 | `91606ebf` | 43 |
| `2026-11-10-pai-alcance-8dc7044` | `091337` | FE | `c95aa82` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 73 | 1017 | 21.1 | 864 | 1.9 (10) | 0 | 0 | `f4ef40ab` | 60 |
| `2026-11-10-pai-alcance-8dc7044` | `091218` | FE | `8dc7044` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 73 | 912 | 20.6 | 799 | 1.7 (9) | 0 | 0 | `956044ea` | 42 |
| `2026-11-10-ocarina-s13b-fe5aea3` | `182916` | Ocarina | `fe5aea3` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 271 | 2558 | 60.0 | 39 | 0.1 (25) | 33 | 64 | `c47b0823` | 157 |
| `2026-11-10-janelas-90c3bae` | `084219` | Ocarina | `90c3bae` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 87 | 2885 | 60.0 | 129 | 2.2 (28) | 94 | 72 | `54caaae7` | 110 |
| `2026-11-10-janelas-90c3bae` | `084023` | Ocarina | `90c3bae` | `Main` `win0`: `EDEN_BACK_THREAD_STATS=1; EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0; EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB=0` | — | 118 | 3496 | 57.5 | 99 | 1.9 (34) | 184 | 85 | `2eab5a75` | 140 |
| `2026-11-10-janelas-90c3bae` | `083807` | FE | `90c3bae` | `Main` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 69 | 912 | 20.6 | 796 | 1.7 (9) | 0 | 0 | `be26b676` | 40 |
| `2026-11-10-janelas-90c3bae` | `083643` | FE | `90c3bae` | `Main` `win0`: `EDEN_BACK_THREAD_STATS=1; EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0; EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB=0` | — | 130 | 1835 | 30.0 | 324 | 1.9 (18) | 0 | 0 | `187f054f` | 74 |
| `2026-11-09-revert79-45dca14` | `233815` | FE | `45dca14` | `Pai` `base`: `EDEN_BACK_THREAD_STATS=1` | — | 83 | 1192 | 20.9 | 888 | 2.0 (11) | 0 | 0 | `0cedf399` | 44 |
