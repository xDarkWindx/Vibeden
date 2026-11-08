# Pedido ao revisor: entregas desde `56eb2f5` (planejador, 2026-11-08)

Traga o `dev` em `49d9df4` (`git fetch --unshallow origin dev` se o clone for raso). Leia `AGENTS.md`, `docs/handoff-reviewer.md`
(seções 1 a 3) e o item de cada entrega abaixo. Revise o diff completo de cada lote, de forma independente, e rotule [B]/[D].
Classe por efeito: o tradutor de shader é compartilhado por todos os jogos (FE, Bananza, Pokopia); trate como localizada com
validação ampla, e como contrato onde o item disser.

## Lote 1: deltas dos bloqueantes anteriores (`history/review-queue-2026-11-08.md`)

| Item | Commits | Onde está o relato | Bloqueante que fecha |
| --- | --- | --- | --- |
| S5 B2 (reserva, segunda passada) | `ce076b7`, relato `d951724` | `native-shader-gaps.md` S5.2 | S5 B2 |
| S3 B1 (par UR62:UR63) | `f9c8d98`, relato `337eca9` | `native-shader-gaps.md` S3.2 | S3 B1 |
| O1c B1 (filhos IPC retêm a sessão) | `120cd5f`, relato `0f074c7` | `ocarina-plan.md` O1c.2 | O1c B1 |
| O1c B2 (runner no executor comum) | `6f6c25b`, relato `e7d3710` | `ocarina-plan.md` O1c.3, `history/coder-o1c-b2-mutants.md` | O1c B2 |
| Entrega conjunta | `14d46c8` | `handoff-coder.md` | — |

Ainda sem parecer: 7.5.11 (`gpu-contract-inventory.md`), que continua fila própria.

## Lote 2: S9, famílias 1 a 3 (sem relato de entrega ainda; peço que o revisor leia o diff e o teste)

Pedido: `native-shader-gaps.md` S9 (critérios 1 a 3: mudança localizada, efeito pelo `tools/native-lowering-diff`, teste no IR com
valores que distingam operandos). Origem: Fritchii `c9ebb5c3`.

- Família 1, ISETP.EX com acumulação/segundo destino/combine: `9b00ca8`, mutante `3195874`, negativos `37381db`.
- Família 2, F2I com fonte negada: `852f0f9`.
- Família 3, sombra de FADD/FMUL/FFMA/ALD acima da reserva: `7c0f97d`.

Perguntas: (a) o teste prova o valor, não só a codificação, e usa operandos que se distinguem (lição do `0x4a4`)? (b) o caso de
`combine=3` e a recusa que continua valendo estão cobertos? (c) a sombra da família 3 respeita a fronteira da reserva do S5?
(d) alguma forma aceita agora muda a tradução de um programa que já era aceito (risco para os outros jogos)?

## Lote 3: O1g, AV1 pelo FFmpeg (opt-in, padrão `gav1`)

Pedido `ocarina-plan.md` O1g.0 (com o esclarecimento do fallback só na abertura), relato O1g.1 e
`history/coder-o1g-validation.md`.

- `5849f24` pacote FFmpeg com AV1 (porte em bloco da seleção de pacote do Eglantine `78743f3`, MSVC/Linux amd64).
- `1f9ee8c` backend dav1d/hardware, chave `EDEN_NX2_AV1_DECODER=gav1|ffmpeg`, fallback visível só na abertura.
- `c364262` testes (pixels, metadados, reset, compatibilidade do pacote com h264/vp8/vp9 e o decodificador do VIC).

Perguntas: (a) o caminho padrão `gav1` mudou além da leitura da chave e da escolha de ponteiro? (b) falha depois da abertura
cai no `decode_error` sem trocar de backend? (c) propriedade e tempo de vida de frame/`opaque_ref`, threads e reset corretos?
(d) o pacote novo preserva o que o FE e o Bananza usam (h264/VIC)? (e) a chave está em `env-switches.md` com destino?

## Fora do pedido

`ee39564` (`tools/native-lowering-diff`) é ferramenta de diagnóstico: leia só se a contagem do S8 (0 de 135 contra 93) precisar
de conferência. Os demais commits desde `56eb2f5` são docs do planejador (O0.x, S7, S8, handoff).

## Não compila na nuvem (o build do usuário é a primeira compilação)

`nx2_audio_services.h` com tipos reais, `audio.cpp`, e o que o O1g.1 lista como pendente do MSVC/Windows. Não peço execução de
jogo nem A/B. Execute harness só com suspeita fundamentada (AGENTS 2).

## Entregar

Parecer em `docs/history/review-queue-2026-11-08.md` (nova seção) com veredito por lote, [B]/[D], e o que depende do Windows.
Atualize `handoff-reviewer.md` e dê o commit do handoff por último.
