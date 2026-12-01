# Pedido em aberto ao revisor

Os desenhos 10.140 a 10.145 e os diffs da caixa têm parecer em `critical-path-study.md` 10.146.
P1-B1, P2-B1, B2a, desvio N2 e HD1 aprovados. Para a promoção, ver `windows-pending.md`.

**Primeiro:** o diff do conserto do HT1 (10.156, o FE travado) quando chegar; e a terceira regra de 10.156 (todo pacote
diz travas novas, esperas novas e trabalho na trás; pacote sem as três linhas volta). A correção do SB2 (sem fusão na
render) e a forma nova do HT (cópia pelo leitor) estão lá.

Os sete [B] de 10.146 foram aceitos em `critical-path-study.md` 10.147. **A ler:** 10.152, o contrato SB (lote de
downloads e submissão por posição; a raiz é `QueueDownload` na metade de buffers da trás); 10.153, U4, DC3, IU1 e UB2
em texto de pacote (a lacuna do memo do U2 fecha com a época de retirada e o último uso do pool guardado); 10.151
(F1 em `none`, U5 retirado, as perguntas do U3).
As fatias que podem seguir estão no parecer. Páginas voláteis (10.112) aguardam F3 com os três bloqueios de 10.113.

**U1 (10.140)** no `dev` em `c3732f2f..e2f83788`; pede-se a leitura do diff (dono único; limpeza no `Reset`; o caminho do `Reset` recusado).

**U2 (10.140)** no `dev` em `521352cc..54b93bbc`. Desvios a ler: janela de 2^16 em vez da distância com sinal pura (página dormente
na virada); 0 como "nenhum pacote"; o carimbo do `StampWrite` passa a crescer depois de 2^32 (muda o caminho de hoje,
lado de esperar). Lacuna anotada para o U4: marca grudenta pulada (memo de alvo, pool guardado) também pula a posição.

**HT1 (10.144)** no `dev` em `81d332ba..05ab8555`; pede-se a leitura do diff. Pontos: ligado sob `gpu_written_lists`, sem política própria;
as cópias de tabela não pedem `scheduler.Flush()` (o tick fica no chunk aberto, HT-B1 do HT3); DMA postado só sobre
página de tabela pula a cópia ("produtor sem cópia").

**U3, commits 2 e 3 (10.151)** no `dev` em `2d85be4e`, `32c19d85`; pede-se a leitura do diff. Pontos: a fonte é limpa depois do `Stop` da render;
`DiscardContainedImages` também passa a imagem nova (fora da lista literal).
