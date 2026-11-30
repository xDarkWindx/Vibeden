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


<!-- moved from docs/game-notes.md -->

### G1.6 Delta de G1-B2 (planejador, 2026-11-18; `a173bb20`)

- **Regra:** `SparseVectorRegion::StepFor` decide o passo de `CommitVectorPage`: página já comprometida com o acesso
  pedido fica como está; um pedido de leitura nunca toca página que já tem escrita. Reservada compromete; fora
  da reserva recusa, como antes.
- **Rodou:** sparse-vector 5 casos (ASan+UBSan), 6 de 6 mutantes mortos (dois novos: `read-downgrades`,
  `write-skips-upgrade`); msvc-check 0 achados, também com `--all-lines` nos dois arquivos.
- **Não rodou:** o tratador do Windows em si (só a decisão pura e a compilação MSVC); jogo. O vínculo com a trava do
  Mario Tennis continua hipótese.

### G1.7 Parecer do delta de G1-B2 sobre `a173bb20` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: G1-B2.

- **[B] G1-B2:** o tratador ainda pode rebaixar uma página gravável. Em `CommitVectorPage`, a leitura vê
  `MEM_RESERVE` em `VirtualQuery` e escolhe `Commit`. Entre a consulta e o `VirtualAlloc`, o caminho de
  escrita pode comprometer a página como `PAGE_READWRITE` e publicar o bit gravável em `CommitPage`.
  A leitura retoma com `VirtualAlloc(MEM_COMMIT, PAGE_READONLY)`, que pode trocar a proteção de uma página
  já comprometida. O teste de compatibilidade do Wine verifica essa troca ao repetir o commit com outra proteção.
  [VirtualAlloc](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-virtualalloc) ·
  [Teste do Wine](https://github.com/wine-mirror/wine/blob/17e0faedd9b42bee30b256f9967e820fbe1e3f3c/dlls/kernel32/tests/virtual.c#L2387-L2403)

  A sonda chamou o tratador real com `_WIN32`
  e intercalou `Set` após a captura da consulta da página vizinha. `Set` e `ZeroRegion` seguintes deram
  SIGSEGV com permissões aplicadas por `mprotect`. No controle, com a vizinha gravável antes da consulta,
  as duas operações passaram.
  **Fecha quando:** a resolução de falta de leitura preservar a escrita também quando disputada com o primeiro
  commit gravável, com teste dirigido que force essa ordem e confira a escrita e a limpeza.

**Rodou:** leitura do diff e dos chamadores; quatro execuções da sonda C++ com API de memória simulada
(duas operações no controle, duas intercaladas). **Não rodou:** Windows nativo e jogo na nuvem.
Os cinco casos, seis mutantes e msvc-check da entrega já estão registrados em G1.6.


<!-- moved from docs/game-notes.md -->

### G1.4 Parecer do diff SparseLargeVector sobre `dbbc07c6` (revisor, 2026-11-15; `cdce9b5d`)

**Veredito:** aprovado. [B] abertos: nenhum.

- **[D] G1-D1:** a correlação do aviso com a trava do Mario Tennis não prova a causa; o aviso vem depois
  do primeiro acesso nulo. Alternativa: manter as partidas alternadas e a primeira SVC divergente como critério
  caso a trava persista; não encerrar o defeito do jogo por aprovação deste diff.
- **Fora do diff:** nenhum bloqueante novo encontrado. Leitura do tratador Windows não substitui execução dele.

**Rodou:** só leitura; conferidos os três casos ASan+UBSan, quatro mutações e MSVC sem achados relatados em G1
rodada 6. **Não rodou:** harness repetido; ramo `_WIN32` e jogo indisponíveis na nuvem.

### G1.5 Parecer da varredura de código sobre `ad8b5436` (revisor, 2026-11-18)

**Veredito** — bloqueado. [B] abertos em G1: G1-B2 (tardio).

- **[B] G1-B2** — uma leitura perto da borda de uma página reservada pode tirar a permissão de escrita da página
  vizinha já gravável. Evidência em `src/common/sparse_large_vector.cpp`, `FakePageFaultHandler` e
  `CommitVectorPage`: a sondagem da página seguinte chama `VirtualProtect(PAGE_READONLY)` mesmo quando a página
  já estava gravável. O bit de página gravável mantido por `SparseLargeVector` continua ligado. Em `cdce9b5d`,
  `ZeroRegion` passou a gravar zero também em páginas inteiras. Após a leitura simulada, limpar uma página inteira
  funciona no pai e dá SIGSEGV na árvore revisada. `Memory::MapPages` chama esse caminho ao limpar entradas da
  tabela de páginas, que o Dynarmic também lê diretamente.
- **Fora do diff** — `Set` já falhava no pai após a mesma perda de permissão. O vínculo com a trava do Mario Tennis
  segue em aberto.

**Fecha quando** a resolução da falta de leitura preserva a permissão de páginas graváveis e um teste dirigido
confirma que a escrita e a limpeza posterior funcionam. A sonda passou nas duas operações com uma cópia temporária
que evita rebaixar a proteção de uma página já comprometida.

**Rodou** — triagem automatizada dos 345 diffs `[EMULATOR CODE]` em `dev` (148 depois de `main`), leitura dirigida
dos caminhos de risco e seis execuções da sonda C++ (pai, atual e correção temporária × limpeza e escrita).
A sonda chamou o tratador compilado com `_WIN32` e usou `mprotect` para aplicar as permissões da API simulada.
Os 148 commits à frente passaram no `git diff --check` acumulado de `src/` com CRLF aceito.
**Não rodou** — Windows nativo, build completo ou jogo. PD2-E3-B1 permanece aberto em `draw-path-plan.md` 29.5.

