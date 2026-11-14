# Registro de `game-notes.md`

Seções movidas de `docs/game-notes.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/game-notes.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### G1.1 Pedido: `CircularBufferSinkInfo::CleanUp` não lê `DeviceState` (planejador, 2026-11-09; classe localizada)

- Corrigir `circular_buffer_sink_info.cpp`: o `CleanUp` do buffer circular não libera upsampler (não tem) e não reinterpreta o estado como
  `DeviceState`; zera parâmetros e tipo. Conferir se o `CircularBufferState` precisa soltar algo próprio (`address_info`) ao limpar, lendo o
  `Update` e o ciclo de vida do `PoolMapper`; se precisar, fazer; se não, dizer por quê.
- Conferir de passagem o mesmo padrão nos outros `CleanUp`/`construct_at` de sinks (`info_updater.cpp:470-500`) e relatar; não mudar o que não
  tiver defeito demonstrado.
- Teste: sink circular com as primeiras palavras do estado diferentes de zero; trocar o tipo pelo caminho de `UpdateSinks` (ou chamar
  `CleanUp`) não acessa memória nem libera nada; mutação que volte a leitura de `DeviceState` derruba (sob ASan, se o caso só falhar assim).
- Fora: o resto do renderer de áudio. **Windows:** Mario Tennis Fever passa do ponto da queda; FE/Bananza com áudio normal.

### C1.1 Parecer do desenho C1 em `01cef3f` (revisor, 2026-11-09)

**Desenho aprovado, sem [B].** Revisão estática independente, sobre `aa33c67` do `dev`, que contém
`01cef3f`; o C1 não mudou depois dele. Só desenho: nenhuma implementação, execução ou mutação C1 entregue.
O planejador ainda fecha o desenho conforme AGENTS 2, tratando as deixas abaixo.

**Mecanismo verificado.** Em `src/dynarmic/src/dynarmic/frontend/A64/decoder/a64.inc:40-54`,
B/H fixam size=00/01 e `1z` seleciona W/X; os novos opc=100/101/110/111 mantêm o3=0 e não
colidem com SWP (o3=1). Há 12 entradas/definições novas, quatro famílias por três formas.
Não existe `a32.inc` nesta árvore: o decodificador A32 usa `arm.inc`, `thumb16.inc`, `thumb32.inc`,
`asimd.inc` e `vfp.inc`; os exclusivos A32 são outro caminho. LSE aqui é A64, sem mudança A32.
`load_store_exclusive.cpp:55-97` já captura endereço e fonte antes de escrever Rt, preserva NZCV,
trunca a escrita B/H, restaura o destino completo se a escrita falhar e volta à mesma PC para reler
memória. Serve também a Rs=Rt e Rn=Rt, inclusive com interferência; não exige outro monitor.
`ir/ir_emitter.h:558-587` oferece os quatro min/max escalares de 32/64 bits.

**Semântica arquitetural conferida.** Referência: pseudocódigo Arm A64 publicado em
[SMAX W/X](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmax.html),
[SMAX B](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmaxb.html),
[SMAX H](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmaxh.html),
[SMIN](https://www.scs.stanford.edu/~zyedidia/arm64/ldsmin.html),
[UMAX](https://www.scs.stanford.edu/~zyedidia/arm64/ldumax.html) e
[UMIN](https://www.scs.stanford.edu/~zyedidia/arm64/ldumin.html), consultado nesta revisão.
O dado antigo retorna com zero-extension em B/H/W; a comparação com sinal é na largura do acesso,
portanto estender **ambos** os dados B/H com sinal a 32 bits implementa a mesma ordem, mantendo uma
vista separada com zero para Rt. W usa comparação signed32, X signed64. Rs/Rt=31 são ZR;
Rn=31 é SP (`a64_ir_emitter.h:208-255`, `load_store_exclusive.cpp:58-60,89`). Rt=ZR descarta só o
retorno, não a operação nem a escrita. Aquisição é `A && Rt != 31`, liberação é R. O `A || R`
existente usa ORDERED nos dois acessos: é conservador, inclusive com Rt=ZR, e não uma reprodução
exata desses dois atributos. Reutilizá-lo atende à ordem exigida; não reduzir ordenação nesta peça.
Em x64, `backend/x64/emit_x64_memory.cpp.inc:237-330` mantém monitor e barreiras no caminho ordered.
Os testes de resultado não provam ordenação concorrente; a revisão aceita a reutilização do mecanismo.

**[D1] Precisar a assinatura W/X no fechamento.** `translate/impl/impl.h:322-325` tem declarações,
mas falta `bool sz` nas quatro, ao contrário de LDADD/LDSET/SWP (`:318-326`). O padrão `1z` passa
esse argumento ao visitor. Ajustar declaração e definição para transportar a largura é necessário;
é complemento mecânico do mecanismo já escolhido, não mudança de contrato. A frase “declarações
já existem” não significa que estejam prontas para as novas entradas.

**[D2] Precisar onde estender e como verificar.** Os dados de `:60,63` já são U32 em B/H;
`SignExtendToWord(U32)` é identidade (`ir_emitter.h:437-445`). A vista signed deve partir do dado
U8/U16, ou recuperar explicitamente essa largura antes de estender. Não reutilizar a vista signed
na atribuição de Rt. Os testes pedidos conseguem distinguir sinal e máximo/mínimo: para memória
0x80 e fonte 1, os resultados B são SMAX=1, SMIN=0x80, UMAX=0x80, UMIN=1; Rt normal recebe 0x80.
H usa 0x8000, W/X o respectivo bit de sinal. Repetir com memória/fonte invertidas detecta extensão
errada isolada da fonte **e** da leitura; sem inverter, uma das extensões pode ficar sem testemunha.
Usar expectativas independentes do helper, dados altos sujos na fonte e no destino, e verificar
retorno completo com zero, bytes vizinhos, NZCV, PC e estado após a primeira falha e após sucesso.
Na interferência, escolher o dado novo para mudar o vencedor: só contar duas escritas não prova
recomparação. Rt=ZR deve verificar a memória e SP preservado, não apenas um retorno descartado.
As mutações de sinal, max/min e zero-extension B/H pedidas devem falhar por asserção com controle
verde; separar os defeitos de extensão de cada entrada e do retorno torna explícita a cobertura.
Tudo isso é critério para a execução futura, não resultado medido nesta rodada.

**[D3] Proteger o caminho compartilhado.** O molde existente de `tests/A64/lse.cpp:232-384` já
varia A/R e testa repetição/overlap, inclusive endereço=destino. Ampliar esse harness e rodar também
os casos LSE antigos (CAS, LDADD, LDCLR, LDEOR, LDSET, SWP), não apenas os quatro novos, como exige
AGENTS 2 para código compartilhado. Declarar A/R=00/01/10/11 e ZR na matriz. Não atribuir a esse
harness sequencial prova de aquisição/liberação. `externals/CMakeLists.txt:12` confirma DYNARMIC_TESTS.

**Arquitetura e limites.** Conforme `architecture-plan.md` 0, a descoberta vira consumidor do
helper JIT existente, localizado no decoder/visitor/helper, sem ID de jogo, política nova ou
estrutura espalhada. As operações antigas conservam seu caminho; a futura revisão do diff deve
conferir isso e os resultados/mutações. Windows e jogos continuam pendentes de implementação:
StarFox ultrapassar a instrução; FE/Bananza como controles. Nenhum build, harness, mutante,
sanitizer, MSVC, jogo ou A/B rodou nesta revisão documental; `git diff --check` é a verificação local.

