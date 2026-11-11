# Revisão das ferramentas pendentes de 2026-11-11

## Estado

| Peça | Estado | Fonte |
| --- | --- | --- |
| Conversor de perfil de CPU e correções | `bloqueado`; Tools-B1/B2 | Tools.1 |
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
