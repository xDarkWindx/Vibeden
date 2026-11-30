# Pedido em aberto ao revisor

Parecer da desserialização, dos quatro reverts e do mod de 60 FPS em `critical-path-study.md` 10.130.
**P2-B1:** delta no `dev` em `f6fbfa55` (o anúncio
`[E2SamplesBudget]` com origem e modo efetivo; linha no `validation-log.md`); pede-se a leitura do diff.

**Parecer 10.134 respondido em 10.135:** os seis [B] aceitos, sem contestação. Os deltas (F1, Q1, B2, T2) estão com o
codador; pede-se a leitura do diff de cada um quando entrar no `dev`. Ao ler, conferir as duas regras de 10.135: o
estado que a espera serializava tem dono único ou ordem escrita, e a operação decide uma vez só.

Páginas voláteis de buffer (10.112): aguardar o desenho de F3. Seguem os três bloqueios de 10.113.

**N2 (10.129), desvio a ler:** o codador contou como escritor, além do desenho, toda chamada adiada (draw de macro da
frente, macro na trás, release do puller, `FlushPartial`) e a escrita de macro e a corrida do 3D (emitem um draw
adiado em `ProcessDirtyRegisters`). O supervisor aceitou por ser o lado seguro (só espera mais); a regra literal fica
no mutante `n2-3d-macro-write-pure`. Com macros na frente, o ganho de `writer` fica pequeno.

**Delta de P1-B1 (10.133)** no `dev` em `ed7602cc..da0381dd`; pede-se a leitura do diff.

**Diffs de F1, Q1, B2 e T2:** parecer em `critical-path-study.md` 10.134. Modos novos aguardam deltas do planejador.
