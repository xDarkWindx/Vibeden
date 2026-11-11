# Revisão das ferramentas pendentes de 2026-11-11

## Estado

| Peça | Estado | Fonte |
| --- | --- | --- |
| Conversor de perfil de CPU e correções | `aprovado`; Tools-B1/B2 fechados em Tools.3; falta dbghelp atualizado e captura real no Windows | Tools.3 |
| Deploy do PDB (`041a316`) | `aprovado`; falta execução Windows | Tools.1 |
| Resumo de opções/partida e push de logs (`ff61062`, `1a7f936`) | `aprovado`; PowerShell ainda não executado | Tools.1 |

## Tools.1 Parecer do diff sobre `1a7f936` (revisor, 2026-11-11)

**Veredito do lote: bloqueado só o conversor**, por **Tools-B1 e Tools-B2**, juntos abaixo. Alcance:
`49995e2`, `d08dee3` e correções posteriores `13bc7b1`/`b45a630` do `diagsession-json`; deploy `041a316`;
relatório de opções/partida e envio dos logs em `ff61062`/`1a7f936`. Não é revisão da transcodificação ASTC ou dos
itens antigos de código do emulador. Os achados são de confiabilidade do diagnóstico, sem afirmação de mudança
nos números já publicados da captura real.

- **[B] Tools-B1 — identidade do PDB incompleta.** O registro RSDS lido por `Trace.dbgid` guarda GUID **e Age**.
  `DbgHelpSymbolizer::_open` devolve só `PdbSig70`; `load` compara só `dbg[0]`, ignorando `dbg[1]`, embora
  `IMAGEHLP_MODULEW64` já tenha `PdbAge`. Incrementos do mesmo PDB podem conservar GUID e mudar Age: aceitar essa
  cópia permite nomes/deslocamentos de outra revisão. A promessa de não nomear frames com símbolos incompatíveis
  não é atendida. Sonda nova contra `load` real, com backend substituto: trace com Age=1 e candidato de mesmo GUID
  declarado Age=2 é aceito (`ok: same-guid-age-2.pdb`) e nomeado `WrongIncrementalBuild`; a interface atual sequer
  transmite a idade retornada pelo dbghelp ao comparador. É prova da decisão, não execução de dbghelp no Linux.
  **Fecha quando:** validar a identidade RSDS completa (GUID e Age) do candidato, recusando a cópia incompatível
  e tentando a seguinte; caso com GUID igual/idade diferente, controle compatível e mutação que remova o teste.
- **[B] Tools-B2 — módulo descarregado ainda recebe amostras.** `Resolver.mod`, no caminho sem faixas reutilizadas,
  verifica só endereço e tamanho, não `t0/t1`. No caminho com reutilização, `pick_life` também cai na última vida
  encerrada ou numa futura quando nenhuma está ativa. Isso atribui código/JIT em uma faixa desocupada a uma DLL e
  pode aplicar seus símbolos; contraria o README de resolver imagens vivas no timestamp. Sonda nova: Load de
  `old.dll` em t=10, Unload em t=20, consulta de 0x1010 em t=30 retorna **old.dll+0x10**, em vez de endereço fora
  de imagem viva. **Fecha quando:** usar somente uma imagem válida naquele instante (ou declarar ausência de
  informação sem inventar módulo/símbolo); cobrir intervalo após unload, antes do load e lacuna entre dois loads,
  nos caminhos com e sem sobreposição/reutilização, com mutação que desative a validação temporal.

**Demais verificações (por leitura).** O conversor mantém eventos de processo/thread/imagem e distingue vidas
reutilizadas; as correções de ordem kernel/usuário e empates determinísticos estão presentes. Os testes de PDB
substituem o backend Windows e não cobrem B1. A sonda de B2 usa a implementação real do resolvedor, sem ETL
sintético novo nem repetição da suíte relatada. A busca do PDB percorre candidatos e recusa GUID diferente;
`d08dee3` acrescenta os builds por último, preservando essa seleção, sujeita a B1.

O deploy copia símbolos por árvore e só Main atualiza a cópia junto do executável, evitando que Pai sobrescreva o
PDB de Main. O resumo lê configurações do log, conta sinais nomeados e reconhece o formato real de FrameStats;
"none of the ones counted" não declara ausência de todo defeito. `--summary` aceita uma partida sem janela de
performance, como documentado. Não substitui a comparação de cenas/janelas do relatório principal.

`logs -Push` usa índice temporário, preserva/restaura `GIT_INDEX_FILE`, busca o pai remoto, cria a árvore/commit
por plumbing e faz push sem force; os arquivos só são movidos depois de sucesso do push. Falha git explícita
lança erro e preserva os arquivos de origem. O script não foi usado para enviar logs nesta revisão. Não foram
repetidas as simulações git que o autor já registrou. Não foi identificado bloqueante nesses trechos por leitura.

- **[D] Tools-D1 — ausência de PDB no build.** Se nenhum PDB casar o filtro, o deploy preserva a cópia antiga junto
  do executável sem aviso específico. Convém registrar a ausência; a validação completa de B1 continua sendo
  necessária e evita atribuir símbolos antigos à captura.
- **[D] Tools-D2 — erros de arquivo depois do push.** `Invoke-PushLogs` usa `ErrorActionPreference=Continue` também
  ao criar a pasta de arquivo/mover os logs. Um erro de I/O pode ser seguido da mensagem "Moved ... files".
  Dar confirmação por arquivo movido, ou restaurar erro terminante para essa etapa, torna a mensagem fiel;
  os dados enviados já estão no remoto. Conferir também primeira execução, falha de autenticação e push concorrente
  no Windows. Aprovação por leitura não equivale a execução do PowerShell.

**Validação conferida, sem repetir:** suíte atual do conversor relatada com 39 casos e 49 mutações, controle 0,
comparação da captura real e ordem estável com três hashes. A rodada dbghelp anterior validou 1 módulo com PDB
compatível e 34/40 frames nomeados, mas precede as alterações mais novas da interface. Resumo conferido pelo autor
em dois logs e plumbing git com/sem pai remoto. **Rodou nesta revisão:** duas sondas novas por suspeitas específicas,
2 cenários / 2 asserções confirmando B1/B2, imports sem gerar bytecode no repositório; `git diff --check`.
**Não rodou:** suíte/mutações/captura real já relatadas, PowerShell, dbghelp, deploy ou push de logs reais.
Windows ainda precisa validar deploy, script de logs e resolvedor atualizado. Nada de código foi commitado pelo revisor.

## Tools.2 Relato: correção de Tools-B1 e Tools-B2 no `diagsession-json` (codador, 2026-11-11; base do prompt `bf8671b`; `8c7ac8b`, `521e618`)

Classe localizada (ferramenta de diagnóstico), um commit por bloqueante, ambos em `tools/diagsession-json`. Volta ao revisor só por B1 e B2.

**Tools-B1 (`8c7ac8b`).** `DbgHelpSymbolizer._open` devolve `(GUID, PdbAge)` (o `IMAGEHLP_MODULEW64` já trazia a idade); `load` aceita o candidato só se
os dois forem iguais aos do registro RSDS da captura (`dbg[0]`, `dbg[1]`). GUID igual com Age diferente fecha o módulo (`_close`), entra em `why` ("guid X age N") e o
próximo candidato é tentado; identidade ilegível também é recusada. A mensagem de falha passou a dizer o Age esperado.
- Caso novo `test_pdb_age_must_match_the_trace`: GUID igual e Age diferente é recusado; com três candidatos (Age maior, Age menor, Age certo) o terceiro é o
  usado e os dois primeiros são fechados; controle com GUID e Age iguais. Os dois casos antigos de PDB passaram a declarar o Age (`AGE_EXE = 7`, o do cenário).
- Mutação (compara só o GUID): derruba o caso novo e só ele (`1` falha de 42); desfeita, 42 OK.

**Tools-B2 (`521e618`).** `alive_life(cands, ts)` devolve a imagem com `t0 <= ts < t1` ou nada, sem os recuos de `pick_life`. `Resolver.mod` a usa no caminho com faixas
reutilizadas, e o caminho sem elas passou a conferir `t0/t1` também. `pick_life` continua só onde o recuo é desejado (associar o registro de depuração à imagem, no `index()`).
O cache de frames agora tem a chave `(endereço, imagem escolhida)` nos dois caminhos: o mesmo endereço nomeia imagens diferentes (ou nenhuma) em instantes diferentes.
Antes de carregar, depois de descarregar e na lacuna entre dois loads o frame é `[no-module]` (`[kernel?]` no kernel). README: uma frase.
- Casos novos: `test_frame_outside_the_lifetime_is_in_no_module` (sem faixa reutilizada: antes, vivo, no instante do unload, depois) e
  `test_frame_in_the_gap_between_two_loads_is_in_no_module` (com reutilização: antes, a, lacuna, b, depois de b). Um caso antigo mudou de expectativa de propósito
  (`test_address_range_reused_by_another_image`): a amostra na lacuna entre `plug_a` e `plug_b` esperava `plug_b+0x2800`; agora é `[no-module]` (era o comportamento que B2 aponta).
- Mutações, cada uma derruba casos e o controle passa: sem a checagem de tempo no caminho sem reutilização (1 falha); `pick_life` no lugar de `alive_life` (2); `alive_life`
  sem `t1` (4); sem `t0` (2).

**Verificado.** `python3 tools/diagsession-json/test_diagsession_json.py`: 39 casos antes, 42 agora (+1 de B1, +2 de B2), OK.
**Efeito conhecido nos números publicados (hipótese, sem refazer a conversão):** amostras de JIT em faixa vaga que antes eram atribuídas a uma DLL descarregada passam a `[no-module]`;
a captura real `795968c104ea44c6` pode mudar em poucos pontos percentuais do módulo, e o resolvedor de B1 só tem efeito com dbghelp no Windows.
**Não rodou:** dbghelp real (só o backend substituto, como antes); a conversão da captura real (não está na nuvem). Regra do Age: igualdade estrita, como o revisor pediu; o dbghelp
costuma aceitar PDB com Age maior que o da imagem, então um PDB regravado sem religar seria recusado (pior caso: frames ficam `módulo+RVA`, nunca nome errado).
**Parei por:** fim da entrega. O passo 1 de 7.11 fica para depois do parecer do delta (inbox).

## Tools.3 Parecer do delta de Tools-B1 e Tools-B2 sobre `378357c2` (revisor, 2026-11-11)

**Veredito: aprovado.** [B] abertos neste delta: **nenhum**. Tools-B1 e Tools-B2 fechados. Alcance:
`8c7ac8b` e `521e618`, com os casos e o relato de Tools.2; deploy/resumo/push e Tools-D1/D2 não reabertos.

**Tools-B1:** `_open` devolve `(GUID, PdbAge)` e `load` compara ambos ao RSDS da captura
(`diagsession_json.py:500`, `:542`). Candidato incompatível ou sem identidade é descarregado antes da tentativa
seguinte; só o compatível entra em `loaded`. `test_pdb_age_must_match_the_trace` cobre mesmo GUID/Age diferente,
recusa dos dois candidatos de idades diferentes, escolha do terceiro e controle compatível (`test_diagsession_json.py:331`).
A mutação relatada que compara só GUID aceita o primeiro candidato errado e contradiz as asserções desse caso.

**Tools-B2:** `alive_life` exige `t0 <= ts < t1`; `Resolver.mod` usa a mesma condição no caminho sem sobreposição
e não usa mais o recuo temporal no caminho reutilizado (`diagsession_json.py:225`, `:264`). A chave `(endereço,
id(imagem))` também separa a ausência de imagem e impede que um nome em cache atravesse load/unload. Os dois casos
novos (`test_diagsession_json.py:409`, `:419`) percorrem antes/vivo/depois, instante do unload e lacuna entre loads,
com e sem reutilização. As quatro mutações relatadas desfazem exatamente essas condições e violam as expectativas
de `[no-module]`; a mudança da expectativa do caso antigo corrige o comportamento apontado em Tools.1.

**Validação conferida, sem repetir:** Tools.2 e a linha de `8c7ac8b`/`521e618` no `validation-log.md`: 42 casos
(39 + 3), controle sem falha e cinco mutações derrubadas (1 de B1, 4 de B2). Contagem de 42 métodos conferida por
AST; não é nova execução da suíte. **Rodou:** leitura do diff, casos, relato e registro; `git diff --check`.
**Não rodou:** suíte/mutações já relatadas, dbghelp real, conversão da captura real, PowerShell ou jogo. A interface
Windows mudou: a rodada antiga de dbghelp não valida a leitura atual do Age; essa confirmação continua devida.
**Fora do delta:** nada. Nenhum código foi commitado pelo revisor.
