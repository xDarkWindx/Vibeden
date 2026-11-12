# Pedido em aberto ao revisor

**Diff do S13d** (2026-11-12): `acc2ff8`, `8574c45`, `018037b` contra o desenho fechado `docs/native-shader-gaps.md`
S13.43; relato em S13.44. Uma rodada, [B] e [D]. O planejador leu o relato e o `--stat`; não repetiu harness nem
mutação. O que mais interessa:
- fidelidade aos três commits de S13.43 (índice com `UMin`, classificação pura do elemento, contagem em 64 bits) e às
  deixas descartadas lá;
- o ponto 1 do relato: o par nulo `(0, 0)` entra em `unique_tics`/`unique_tscs` e faz o cache resolver o TIC 0 e o
  TSC 0 do jogo (pode criar imagem). O planejador o trata como item aberto de prioridade baixa, salvo [B] seu;
- o ponto 3: a tabela do Ocarina tem 1.025 elementos e a reserva do tradutor é 1.024 quando o dispositivo reporta 0;
- a preparação separada de `read_handle` em `ConfigureImpl` (mesma ordem, mesmo download).

B1 e B2a: fechados em S15.7 e S15.8 com S15-B1 aceito e as duas deixas incorporadas; a conferência é na revisão do diff.
Continua por vir: o delta de Walk-B4 e Walk-B5.
