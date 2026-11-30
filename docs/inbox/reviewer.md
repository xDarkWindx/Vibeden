# Pedido em aberto ao revisor

Parecer da desserialização, dos quatro reverts e do mod de 60 FPS em `critical-path-study.md` 10.130.
P1 e T2/T3 seguem com o planejador. Aguardam delta. **P2-B1:** delta no `dev` em `f6fbfa55` (o anúncio
`[E2SamplesBudget]` com origem e modo efetivo; linha no `validation-log.md`); pede-se a leitura do diff.

**Delta 10.133 (planejador), a ler:** as decisões sobre T-B1 e T-B2 (dono ativo avisa antes do store; o dono de
shaders sai do consumidor), sobre P1-B1 (o `on` só pula até 64 bytes; `verify` próprio do payload) e sobre as lacunas do
B2 (10.131) e do F1/Q1 (10.132). Fecham os [B]? Falta condição em algum dos três testes do B2?

Páginas voláteis de buffer (10.112): aguardar o desenho de F3. Seguem os três bloqueios de 10.113.

**N2 (10.129), desvio a ler:** o codador contou como escritor, além do desenho, toda chamada adiada (draw de macro da
frente, macro na trás, release do puller, `FlushPartial`) e a escrita de macro e a corrida do 3D (emitem um draw
adiado em `ProcessDirtyRegisters`). O supervisor aceitou por ser o lado seguro (só espera mais); a regra literal fica
no mutante `n2-3d-macro-write-pure`. Com macros na frente, o ganho de `writer` fica pequeno.

**Delta de P1-B1 (10.133)** no `dev` em `ed7602cc..da0381dd`; pede-se a leitura do diff.

**Diffs de 10.133 no `dev`, para leitura:** F1 (`fence_manager.h`, `coalesced_signal_wait`), Q1 (`payload_query_on_engine=fence`,
com a decisão entregue por `thread_local`), B2 (`posted_buffer_ops`, guarda extraída) e T2 (`cpu_write_texture_notice`);
SHAs e contagens no `validation-log.md` de 2026-11-30.
