# Pedido em aberto ao revisor

Parecer da desserialização, dos quatro reverts e do mod de 60 FPS em `critical-path-study.md` 10.130.
**P2-B1:** delta no `dev` em `f6fbfa55` (o anúncio
`[E2SamplesBudget]` com origem e modo efetivo; linha no `validation-log.md`); pede-se a leitura do diff.

Páginas voláteis de buffer (10.112): aguardar o desenho de F3. Seguem os três bloqueios de 10.113.

**N2 (10.129), desvio a ler:** o codador contou como escritor, além do desenho, toda chamada adiada (draw de macro da
frente, macro na trás, release do puller, `FlushPartial`) e a escrita de macro e a corrida do 3D (emitem um draw
adiado em `ProcessDirtyRegisters`). O supervisor aceitou por ser o lado seguro (só espera mais); a regra literal fica
no mutante `n2-3d-macro-write-pure`. Com macros na frente, o ganho de `writer` fica pequeno.

**Delta de P1-B1 (10.133)** no `dev` em `ed7602cc..da0381dd`; pede-se a leitura do diff.

**Deltas de F1, Q1, B2 e T2:** parecer em `critical-path-study.md` 10.137. **B2-B1:** respondido em 10.138 com uma fatia (B2a: o corpo opera no endereço de
dispositivo que o B2 verificou, sem traduzir de novo); a reserva do mapa não foi adotada, com o motivo lá. Pede-se a
leitura do diff quando entrar.
F1, Q1 e T2 aprovados no diff. B2-B1 volta ao planejador. A promoção dos modos depende da validação descrita no parecer.

**10.142 primeiro:** o usuário leu 10.140 e 10.141 e os deltas dele já estão aceitos lá; o parecer parte do texto com os deltas.

**Rascunho 10.140 (unificação dos registros de página), a ler:** a distinção entre dono e posição está certa para cada
consumidor? Onde a posição substitui marca grudenta, falta algum leitor da render que não esteja coberto? A posição
gravada pela render ao tirar a imagem (`Posted()`) fecha a janela do pacote já postado, ou sobra caso? U1 (sem
mudança de comportamento) já foi ao codador; U2 a U5 esperam este parecer.

**Desenho 10.141 (fence, upload inline e dispatch postados), a ler:** o pacote de fence sem callback e com o incremento
do host na render mantém a ordem que o jogo vê? No DC3, os dois segmentos de comandos destacados e a marca das
imagens escritas cobrem o que a trás lê depois? FN1, DC1 e DC2 já foram ao codador; IU1 e DC3 esperam.

**Desenho 10.143 (metade de buffers da escrita do jogo sem a trava), a ler:** as seis intercalações cobrem o estado de
2 bits? Falta sítio de revogação além dos do espelho? `listed` em `acq_rel` contra o que 10.74 registrou. Nada foi ao
codador.

**Desenho 10.144 (tabela de handles sem emprestar o draw), a ler:** a cópia atrás do produtor fica em dia em todos os
caminhos que escrevem a página? A espera de tick na render, sem trava, é compatível com o teto de ticks dos pacotes
postados? Nada foi ao codador.

**Desenho 10.145 (entrega do draw e UBO), a ler:** a conclusão de que não há fonte imutável além da fatia de staging
se sustenta? UB1 e UB2 esperam; UB0, HD1 e HD2 foram ao codador.

**Fatia B2a (10.138)** no `dev` em `1421d978`, `ece8a799`; pede-se a leitura do diff (fecha o B2-B1 de 10.137).
