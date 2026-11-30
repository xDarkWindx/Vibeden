# Pedido em aberto ao revisor

Parecer da desserialização, dos quatro reverts e do mod de 60 FPS em `critical-path-study.md` 10.130.
P1 e T2/T3 seguem com o planejador. Aguardam delta. **P2-B1:** delta no `dev` em `f6fbfa55` (o anúncio
`[E2SamplesBudget]` com origem e modo efetivo; linha no `validation-log.md`); pede-se a leitura do diff.

Páginas voláteis de buffer (10.112): aguardar o desenho de F3. Seguem os três bloqueios de 10.113.

**N2 (10.129), desvio a ler:** o codador contou como escritor, além do desenho, toda chamada adiada (draw de macro da
frente, macro na trás, release do puller, `FlushPartial`) e a escrita de macro e a corrida do 3D (emitem um draw
adiado em `ProcessDirtyRegisters`). O supervisor aceitou por ser o lado seguro (só espera mais); a regra literal fica
no mutante `n2-3d-macro-write-pure`. Com macros na frente, o ganho de `writer` fica pequeno.
