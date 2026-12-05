# Fila de revisões — 2026-11-08

## 1. O1c

**Veredito: ajustar; dois [B], reunidos abaixo.** Revisão independente de `3798531` e `d4798f2`,
exclusivamente na worktree `/tmp/rev-o1c`, HEAD fixo `2cff6dc`. Especificação: O1c/O1c.1 e AGENTS 4
nessa base. O dev atual foi usado somente para publicar este registro e acrescentar a linha de validação;
nenhuma seção de documentação posterior foi consultada. Referências de código abaixo valem em `2cff6dc`.
Verificado significa leitura; contraexemplos não foram reproduzidos no emulador.

**Todos os bloqueantes:**

- **[B] B1 — o lifetime do timer não cobre o dos streams IPC.**
  `src/core/hle/service/audio/nx2_audio_services.h:436-447` cria e desagenda o único timer de cada
  INx2SysmixUserSession. CreateStream entrega um objeto IPC que só conserva a lista e o stream,
  não a sessão nem um dono compartilhado do timer (`:244-247,550-558`). PushIpcInterface cria uma
  interface/sessão independente, sem retenção implícita do objeto pai
  (`src/core/hle/service/ipc_helpers.h:131-151`). Sequência admitida: criar um stream, conservar seu
  handle, fechar o handle da sessão de usuário, abrir/engajar o stream pelo seu handle e por auddmg:u.
  A sessão desagenda o timer, mas não remove nem fecha esses streams; OpenStream/AttachStream ainda
  anunciam sucesso e estado aberto/engajado. Nenhum outro timer os atende, pois Drain filtra owner
  (`nx2_audio_services.h:458-465`). Resultado: anel não drena e evento de dados deixa de progredir.
  UnscheduleEvent esperar o callback resolve a segurança da captura, não essa perda de progresso.
  **Para encerrar:** fechar explicitamente o lifetime/progresso dos streams quando o pai IPC fecha:
  conservar o dreno pelo tempo em que os filhos seguem utilizáveis ou encerrar esses filhos de modo
  observável, conforme o contrato escolhido. Testar fechamento do pai com filho aberto e com filho
  ainda criado, incluindo eventos, attach posterior e encerramento da emulação. Não há requisito
  documentado em O1c que obrigue o guest a manter o handle pai aberto.

- **[B] B2 — o runner pode anunciar mutante derrubado sem falha de asserção.**
  `tools/nx2-audio-harness/mutants.sh:43-46` transforma qualquer status não zero do caso em kill,
  descartando stdout/stderr. Crash, erro de seleção e exceção contam como cobertura. A enumeração
  também não valida status/quantidade; sem casos, o controle pode dizer zero falhas. Em `:59-61`,
  erros são suprimidos com `|| true` e só dois padrões de texto fazem a rodada reprovar: uma falha
  diferente pode chegar a "all killed". Isso não sustenta os 20 kills de O1c.1 como evidência de
  sensibilidade das asserções (AGENTS 5.3; falha da ferramenta não pode fingir validação).
  **Para encerrar:** distinguir falha normal CHECK/REQUIRE de erro do executor, recusar enumeração
  vazia/falha, compilação falha e qualquer resultado não classificado; conferir o controle e os
  controles negativos do protocolo. Reexecutar os 20 mutantes e registrar quais casos falharam por
  asserção. Não é necessário repetir sanitizers só por essa correção de classificação.

**Deixas e conferências adjacentes:**

- **[D] Trava e desagendamento conferidos.** Engage/detach, estados mutáveis, criação/fechamento do
  output e dreno usam o mesmo mutex da lista; o destrutor do stream remove o registro e fecha os
  eventos sob essa trava (`nx2_audio_services.h:90-104,266-279,309-329,458-465`). O destrutor da sessão
  chama UnscheduleEvent sem segurar a trava da lista. O padrão é Wait; UnscheduleEvent remove os
  eventos, incrementa a sequência e espera advance_lock, que cobre o callback; a sequência impede
  reagendamento depois da retirada (`src/core/core_timing.h:112-113`; `core_timing.cpp:179-203,246-287`).
  ShutdownMainProcess encerra serviços e limpa eventos antes de destruir áudio/GPU
  (`src/core/core.cpp:449-463`). Não encontrei UAF da captura de system nessa ordem normal.
  Isso não resolve B1 nem constitui execução de shutdown concorrente.
- **[D] Memória e anel.** CreateStream valida alinhamento dos índices, tamanho mínimo, ausência de
  volta e mapeamento; OpenStream limita frames/canais e exige capacidade inteira para formatos
  conhecidos (`nx2_audio_services.h:301-307,534-539`; `nx2_sysmix_ring.h:62-76`). Drain valida ambos os
  índices antes de dividir a leitura em até duas partes; os cálculos ficam dentro do buffer aprovado
  (`nx2_audio_services.h:469-518`). Formato desconhecido não lê payload e drena sem som, com aviso.
  Remapeamento posterior não é revalidado, limitação declarada em O1c.1. ReadBlock pode consultar a GPU
  em páginas rasterizer-cached (`src/core/memory.cpp:289-306`) enquanto o timer segura advance_lock e
  list.mutex: observar bloqueio/interferência na integração; não demonstrei ciclo de deadlock nesta leitura.
- **[D] Comandos desconhecidos e suposições.** As tabelas só registram os comandos descritos em O1c.1;
  ids ausentes seguem ReportUnimplementedFunction, com número e porta, sem fallback novo nestes serviços.
  O fallback global preexistente use_auto_stub, porém, responde ResultSuccess quando habilitado
  (`src/core/hle/service/service.cpp:70-107`): a afirmação "nunca resposta inventada" depende de estar
  desligado; registrar a configuração efetiva na rodada. Os sucessos/no-ops de comandos conhecidos
  são suposições da referência explicitadas, não confirmação de protocolo Horizon.
- **[D] Escopo e porte.** A entrega é adaptação própria, não porte integral; origem Eglantine 78743f3
  citada nos dois headers e commits. O registro novo compartilha uma lista por LoopProcess e preserva
  o registro/implementação local de aud:u (`audio.cpp:264-272`). Não há seleção por jogo, mudança no
  kernel ou alteração direta dos caminhos FE/Bananza. A exceção de porte em bloco de AGENTS 4 não
  dispensa contratos e testes; tampouco é necessária para justificar esta adaptação declarada.
- **[D] Limites de validação.** Treze casos e as contagens 56 asserções/seis rodadas são relato do
  codador, não reprodução desta revisão. Os testes usam o header puro de produção e estão no CMake;
  não exercitam IPC, mutex, timer, sink nem teardown. A sintaxe com 63 erros de fmt não equivale a
  compilação limpa do serviço. Mantidos build MSVC, tests.exe [nx2-audio], Ocarina com Service_Audio
  e abertura de FE/Bananza; nada disso foi executado aqui. Vazamento não validado.

**Verificação:** somente leitura dos dois commits, O1c/O1c.1 fixos, helpers/testes/harness e código
adjacente IPC, timing, memória, sink e shutdown. Suspeitas que motivaram aprofundar: filho IPC sem
retenção do timer (B1), status indiscriminado de mutante (B2) e ReadBlock no timer (deixa acima).
Nenhum harness, build, sonda executável, mutante, sanitizer, MSVC, jogo, A/B ou consulta externa.
Diff check documental limpo. Retorno: delta dos bloqueantes e do que ele tocar, sem reabrir outros itens.

## 2. S3/S4

**Veredito: S3 ajustar, um [B]; S4 aprovado por leitura com deixas.** Classe localizada.
Revisão de `f58d273`/`4b3aba0` na worktree fixa `/tmp/rev-s3`, HEAD `b53c393`.
Especificação S3/S4 de `fec2741`; relatos S3.1/S4.1 de `b53c393`. Não usei o código
nem documentação posterior do dev como evidência. Referências abaixo valem na base fixa.

**Todos os bloqueantes desta parte:**

- **[B] B1 — o somando UR62:UR63 não é consecutivo depois do mapeamento, mas é aceito.**
  `src/shader_recompiler/frontend/ampere/lower_to_maxwell.h:304-307` mapeia UR62 para R182
  e UR63 para RZ (255). A reescrita nova só mapeia a metade baixa de c (`:313-327`);
  o caminho 0x825 aceita c=182 e lê a metade alta em R183, não RZ (`:893-924`).
  Contraexemplo deduzido: palavra do teste com c=62 (`words[2]=0x0f8e003e`), a=0,
  UR62=0 e R183 não zero: o resultado correto é zero, mas a metade alta recebe R183.
  Nenhum guard recusa esse par. O caso do destino UR62 também escreve R183 como metade
  alta em vez de descartar a escrita em UR63. No 0x2a5 adjacente, as duas metades são
  mapeadas explicitamente (`:867-872`), portanto a equivalência alegada não vale nessa
  borda. Não afirmo que os sete shaders do log usem esse par.
  **Para encerrar:** preservar a semântica de ambas as metades dos pares aceitos, inclusive
  RZ, ou recusar explicitamente a combinação sem suporte. Acrescentar teste de valor no IR
  para c=62 com R183 contaminado, além do destino na borda e mutação sensível ao erro.
  Os pares pares inteiramente dentro dos bancos UR0–15/16–31/32–47/48–61 são consecutivos;
  não é preciso reabrir toda a tradução uniforme para resolver essa exceção.

**Deixas e conferências:**

- **[D] S3 no recorte coberto.** A forma 0x8a5 conserva words[1] integralmente e vira
  0x825, que usa esse u32 como imediato, salva o somando antes de escrever o destino e
  soma low/high com propagação de carry (`lower_to_maxwell.h:320-327,893-954`). A lista
  de uso reserva o banco uniforme e inclui fontes e metades altas (`:70-101,140-157`).
  Guardas diferentes de 7 são recusados antes da tradução vetorial (`:319`); não são
  reinterpretados como predicados vetoriais. Nenhuma outra forma do fork foi importada.
- **[D] O teste verifica valor, com limite concreto.** `native_shader.cpp:7237-7281`
  passa por LowerToMaxwell, decoder e TranslatorVisitor reais (`:577-594`); a máquina
  executa operações IR e trata RZ como zero. Confere produto u64, adição modular do par,
  ambas as saídas e fonte preservada, além da mensagem de recusa do guarda. Não é só teste
  de codificação. Há 6 valores sem somando e 6×6×3=108 combinações com somando; o resumo
  “6x3” em S3.1 abrevia demais os dois laços de seis. Esses casos não cobrem B1 nem
  alias do destino com somando na forma imediata. Os três mutantes novos atingem o
  mapeamento/guarda efetivos e usam o executor comum de falha por asserção. Contagens
  3/2939, 12/729, 46/18174 e dez kills são relato do codador, não reprodução aqui.
- **[D] S4 fica fora dos caminhos frequentes de acerto e relançamento.** As três chamadas
  novas só ocorrem ao inserir rejeição, apagar uma entrada por escrita ou apagar por
  prefixo diferente (`src/video_core/shader_cache.cpp:227-230,243-261`). Não há incremento
  novo no cache hit de shader ou memo hit. Permanecem nesse último o hash e throw/catch
  preexistentes; hipótese de retradução por dispatch não é fato. A instrumentação faz
  incremento atômico em todo evento lento e log nos primeiros 32/depois a cada 1024,
  sob lookup_mutex; não é custo zero nem diagnóstico desligado, mas não instrumenta
  draw/dispatch bem-sucedido. Não muda identidade, dono ou aposentadoria do cache.
- **[D] Limite dos contadores e receita de validação.** Os totais são static de processo,
  comuns a caches/partidas e gráficos/compute; usar deltas identificados por sessão.
  remembered conta gravações no memo, não todas as tentativas: RememberRejection retorna
  sem contar se MappedPrefix for zero (`shader_cache.cpp:252-257`). Ausência de milhares
  não prova sozinha ausência de retraduções. O pai de S3 não contém os contadores de
  4b3aba0: para a comparação sugerida em S4.1, é preciso um build que mantenha S4 e retire
  apenas S3. O roteiro literal “rodar o pai do S3 e ler remembered” não produz esse log.

**Verificação:** somente leitura do diff, especificações/relatos fixos e código adjacente.
A suspeita de quebra da consecutividade no encontro UR62/URZ motivou aprofundar as duas
metades do somando/destino (B1). Contraexemplo deduzido, não executado. Nenhum build,
harness, sonda executável, mutante, sanitizer, MSVC, jogo, A/B ou consulta externa.
Diff check documental limpo. Build Windows, testes e Ocarina/FE/Bananza descritos no relato
continuam pendentes; não houve medição de custo ou confirmação de congeladas resolvidas.
Retorno só do delta de B1 e seus efeitos; S4 não pede novo mecanismo de memo nesta rodada.

## 3. S5

**Veredito: ajustar; dois [B], juntos abaixo.** Revisão localizada de `1ea4676` e
`17f8e3f`, na worktree `/tmp/rev-s5`, HEAD fixo `b9c92f7`. Especificação S5 em
`85d624a`; relato S5.1 em `b9c92f7`. Dev atual usado só para acrescentar esta seção
à fila e a linha de validação; nenhum documento posterior usado como evidência.
Referências de código relativas à raiz e válidas na base fixa. Verificado = leitura.

**Todos os bloqueantes desta parte:**

- **[B] B1 — 0x4a4 troca o imediato somando por multiplicador, e o teste adota essa troca.**
  S5 pede 0x4a4 → 0x424; o diff escolhe 0x824 em
  `src/shader_recompiler/frontend/ampere/lower_to_maxwell.h:335-349`. A tabela distingue
  as formas 0x4a4/0x8a4 e 0x424/0x824 (`ampere_isa_table.h:146,181,305,346`), embora
  ambas sejam IMad e tenham máscaras de campos semelhantes: a máscara sozinha não prova
  a posição do imediato. A forma 0x424, via operand(1)/operand(2), usa o registrador do
  campo 64 como segundo multiplicador e words[1] como somando (form=2 em `:450-470`,
  `:1010-1027`); a 0x824 usa words[1] como multiplicador e o campo 64 como somando
  (`:1040-1073`). O relato chama o resultado do caminho 0x424 de erro porque, com
  multiplicadores zerados, ele devolve 0x3c00: esse é precisamente o resultado de somar
  o imediato, não evidência de defeito nessa forma. O teste novo exige `a*0x3c00+c`
  (`src/tests/video_core/native_shader.cpp:7284-7306`) em vez de `a*c+0x3c00`;
  com a=0,c=0 ele aprova zero e reprova o resultado 0x3c00 requerido pela forma indicada
  na especificação. Provar a fórmula no IR não a torna um oráculo independente da ISA.
  **Para encerrar:** conferir a posição de cada fonte na definição da forma uniforme e
  preservar sua semântica na tradução, com evidência para qualquer divergência de S5.
  Corrigir o oráculo para distinguir multiplicador e somando (zeros e valores distintos),
  incluindo alias do destino, e mutação que troque as formas 0x424/0x824. Não ampliar a
  aceitação de outras formas como consequência. Contraexemplo deduzido, não executado.

- **[B] B2 — a nova segunda passada tem caminho real sem teste sensível no repositório.**
  S5.1 declara que a marcação está completa e nenhum caso precisou da segunda passada.
  Porém `lower_to_maxwell.h:86-87` chama
  `extended_uniform(a) || extended_uniform(c)`: se a é estendido, c não é visitado.
  Exemplo: UIMAD com destino UR4, fonte a=UR16 e fonte c=UR48. A varredura registra
  R200 para a e pula R168 de c; uniform_register(c) detecta R168 abaixo da reserva
  (`:319-329`), e o wrapper precisa refazer o programa (`:3974-3985`). Isso desmente
  a generalização da sonda relatada; a segunda passada é necessária, não apenas defesa
  contra futura lacuna. Os novos testes de reserva usam destino estendido com fonte
  UR4 e c=URZ (`native_shader.cpp:7332-7370`), e o gather usa só UR62 (`:9446`): não
  protegem esse caso. A mutação dupla manual relatada não substitui um teste versionado
  do comportamento novo que falhe sem a correção (AGENTS 5.3).
  **Para encerrar:** acrescentar cobertura do caminho que realmente baixa a fronteira,
  com fontes estendidas em bancos diferentes e valores observáveis no IR, registradores
  gerais ao redor da nova fronteira e modo com spills. Retirar a segunda passada deve
  fazer esse teste falhar, com controle passando. Cobrir também UR16/UR32/UR48 usados
  como fontes e o estado preservado pelas cópias de sombra; aceitar/rejeitar apenas a
  palavra R206 não comprova a independência dos valores. Corrigir/qualificar o relato
  da sonda. Não se exige repetir toda a suíte profunda por rotina; executar a cobertura
  nova e a regressão apropriada ao delta.

**Deixas e conferências adjacentes:**

- **[D] Efeito da reserva conferido.** O mapa UR→R não mudou. A fronteira passa do R168
  fixo ao menor R estendido descoberto; sem estendidos a expressão anterior permanece;
  com spills arredonda para baixo a múltiplo de quatro (`lower_to_maxwell.h:64-74,160-168`).
  A mudança afeta todos os shaders nativos que usam esse banco, não apenas Ocarina:
  comparações de faixas, aceitação direta e grupos emprestados por PrepareRegisterPressure.
  Este salva/restaura quartets e reescreve operandos nas mesmas posições, mas agora pode
  emprestar outros quartets (`register_pressure.h:20-104`; `lower_to_maxwell.h:298-312`).
  A passagem refeita reconstrói instruções/relocações do código original; o floor só
  decresce em domínio finito. Não vi loop infinito nem alteração de dono/thread aqui.
  Isso não substitui a cobertura de valores de B2.
- **[D] Guardas e escopo.** 0x4a4 entrou em uses_uniform_bank e uniform_predication;
  a troca UPn→P6 e sua restauração usam o mecanismo existente. O teste verifica estrutura
  para sete guardas e negação, declarando que o avaliador ignora predicação. A adaptação
  não importou 0x896: seu caso próprio continua em `lower_to_maxwell.h:2648`; as outras
  variantes pedidas foram justificadas pelo codador como já cobertas pelos caminhos
  locais. Não apareceu outra implementação nova que dispensasse revisão de semântica.
- **[D] Relato e limites.** Quatro casos novos e a alteração consciente do gather foram
  lidos. 297 casos/293 antigos, seis status não zero iguais ao baseline, 12/729 no filtro
  padrão, 3/61 no harness e 14 kills/controle 0/18 são resultados do codador, não
  reproduções desta revisão. Comparação de status preserva regressão do recorte, mas
  os seis casos com backend não ligado não são seis testes aprovados. Mutações de S5
  usam o executor comum, porém o mutante que força 0x424 está calibrado contra o oráculo
  contestado em B1. A suíte ampla não confirma uma semântica que os casos não exigem.
  Mantidos build/tests.exe [native-shader], Ocarina e FE/Bananza/Pokopia brevemente em
  jogo, conforme S5; rejeição R206 depende dos uniformes do programa completo, ainda
  desconhecidos. Sem alegar congeladas resolvidas ou custo medido.

**Verificação:** somente leitura dos commits, S5/S5.1 fixos, tabela, formas vetoriais,
avaliador/testes de IR, marcação do banco e PrepareRegisterPressure. As suspeitas da
posição do imediato e do curto-circuito na varredura motivaram o aprofundamento acima.
Nenhum build, harness, sonda executável, mutante, sanitizer, MSVC, jogo, A/B ou consulta
externa executado. Diff check documental limpo. Retorno só do delta dos dois [B] e seus
efeitos no tradutor compartilhado; não reabre outros itens desta fila.

## 4. Correção do S5

**Veredito: `26fa6b2` aprovado por leitura quanto a B1 da seção 3; B1 encerrado.
O S5 completo continua pendente de B2 da reserva; nenhum [B] novo neste delta.**
Revisão na worktree fixa `/tmp/rev-s5fix`, HEAD `26fa6b2`; relato S5/S5.1 lido em
`10133f1`, além da mensagem do commit. Dev atual usado só para publicar os registros.
Não usei alterações posteriores de código como evidência. Referências na base fixa.

**Todos os bloqueantes remanescentes deste recorte:**

- **[B] B2 da seção 3 permanece, sem ampliação de escopo.** `17f8e3f` não recebeu
  correção nem cobertura nova neste delta. O scan ainda usa
  `extended_uniform(a) || extended_uniform(c)` em
  `src/shader_recompiler/frontend/ampere/lower_to_maxwell.h:86-87`; fonte UR16 pode
  pular a visita de fonte UR48, exigindo a segunda passada para baixar R200 a R168.
  A troca 0x824→0x424 não muda os dois campos uniformes nem o problema de cobertura.
  Os testes de reserva continuam usando destino estendido com fonte UR4/c=URZ
  (`src/tests/video_core/native_shader.cpp:7335-7373`). O relato ainda afirma marcação
  completa e ausência de teste versionado da nova passada. Mantida a exigência da
  seção 3: valores independentes de uniformes estendidos e GPRs, com spills, caso
  que falhe retirando a segunda passada e controle que passe. Não declarar o
  `17f8e3f` integralmente validado por causa do encerramento de B1.

**Deixas e conferências do delta:**

- **[D] B1 atendido na implementação.** O mapeamento agora é 0x4a4→0x424
  (`lower_to_maxwell.h:349`), coerente com a forma especificada e com a distinção
  0x424/0x824 da tabela (`ampere_isa_table.h:146,181,305,346`). Words[1] permanece
  intacto e os dois registradores uniformes são mapeados antes de trocar o opcode.
  Para form=2, operand(1) lê o campo 64 e operand(2) materializa words[1] como
  somando; o caso 0x424 chama multiply_low com esses operandos
  (`lower_to_maxwell.h:450-471,1010-1027`). O imediato usa scratch R252; multiply_low
  calcula em R250/R251 e só escreve o destino ao final (`:502-507`), preservando
  multiplicadores que sejam também destino. Guarda e banco não foram alterados.
- **[D] Oráculo e mutação agora distinguem os operandos.** O caso renomeado exige
  `a*m+0x3c00` módulo 2^32 para as três palavras, com 36 pares por palavra e alias
  em ambas as posições de multiplicador (`native_shader.cpp:7284-7309`). Ele traduz
  e executa o IR pelo mecanismo real já conferido na seção 3, não apenas compara
  bits emitidos. Com a=m=0, espera 0x3c00; a regressão para 0x824 produz zero.
  O mutante `uimad4a4-immediate-multiplier` troca exatamente 0x424 por 0x824 e
  pertence à seleção que inclui o teste corrigido
  (`tools/native-shader-harness/ir_mutants.py:19-23,49-52`). Portanto a asserção é
  sensível à troca, por dedução direta do caso. A mensagem do commit relata o kill;
  não executei nem reproduzi a mutação nesta revisão. Os totais de 14 mutantes no
  relato S5.1 ainda citam o nome/expectativa antigos e não são uma rodada nova
  independente comprovada pela leitura desta correção.
- **[D] A reserva é independente do erro aritmético.** Comparando a produção de
  `17f8e3f` com `26fa6b2`, só mudou o destino do lowering de 0x4a4. Não mudaram
  PrepareRegisterPressure, os quartets de sombra, uses_uniform_bank, register_limit,
  arredondamento de spills nem o wrapper de retry. A reserva continua coerente por
  leitura sob as condições já descritas na seção 3, sem outro defeito demonstrado
  neste delta; B2 é a pendência concreta de cobertura, não consequência da fórmula
  errada. A ausência de suporte de shadow para 0x810 continua uma recusa explícita
  preexistente, não fica corrigida pela mudança do imediato ou da fronteira.

**Verificação:** somente leitura da correção, relato fixo, tabela, forma vetorial,
IR/teste/mutante e comparação da reserva adjacente. A suspeita de scratch/alias ao
materializar o imediato e a possibilidade de a correção ocultar alteração na reserva
motivaram conferir multiply_low e os campos preservados; sem novo [B]. Nenhum build,
harness, sonda executável, mutante, sanitizer, MSVC, jogo, A/B ou consulta externa.
Diff check documental limpo. Sem confirmação visual do conserto ou nova validação
ampla; gates Windows do S5 e B2 continuam. Retorno só dos deltas ainda pendentes.

## 5. Lote mecânico

**Veredito: recorte aprovado por leitura, sem [B].** Base do dev atual: `eab10fe`.
Só os commits `87a0289`, `dca637e`, `bbe242c`, `02abcbc`, com os trechos adjacentes
necessários para conferir os efeitos e a substituição do serviço vazio.
**Todos os bloqueantes desta parte: nenhum.** Classificação pelo efeito, conforme AGENTS 2.
Não reabre os pareceres O1c/S3/S5 ou validações de outros itens da fila.

- **[D] `87a0289` — mecânico, redução de log com política explícita.** Os primeiros
  16 eventos e depois os de contagem múltipla de 4096 são registrados, separadamente
  para suspensão e retomada (`src/video_core/engines/puller.cpp:172-186,259-269`).
  As decisões de esperar/retomar, Matches, retirada de native_acquire e estatísticas
  permanecem. Efeitos que qualificam o resumo: os contadores static são do processo,
  compartilhados entre canais/partidas, não uma cota reiniciada por canal ou sessão;
  há incremento atômico em todo evento mesmo com o warning filtrado. Nos eventos
  omitidos também deixa de ocorrer a leitura guest adicional usada apenas na mensagem
  de retomada. A leitura que decide Matches continua em CanResumeNativeAcquire
  (`:153-169`), portanto a supressão não retira a verificação do semáforo. O delta
  declara a retirada dessa leitura extra, e não demonstra custo zero. Não vi mudança
  de protocolo além da observabilidade e trabalho de log declarados. Frequência/custo
  efetivos não medidos nesta revisão.

- **[D] `dca637e` — não era mecânico; localizado, já substituído.** Criar um port
  antes ausente muda o resultado observável da conexão guest: deixa de aguardar o
  serviço para chegar a uma sessão sem handlers. Não é só texto/log, embora reutilize
  integralmente ServiceFramework e não acrescente contrato próprio de timer/stream.
  Para o escopo pedido, a substituição está limpa: d4798f2 removeu a classe
  IAudioDmgManager e seu registro antigo; a busca em src não encontra esse identificador
  e encontra exatamente um RegisterNamedService de auddmg:u, para
  INx2AudioDeviceManagerService (`src/core/hle/service/audio/audio.cpp:270`). Sem
  classe vazia residual nem registro duplicado. Historicamente a afirmação de que
  nenhum comando receberia resposta inventada dependia de use_auto_stub desligado:
  ReportUnimplementedFunction já podia devolver ResultSuccess com essa opção
  (`src/core/hle/service/service.cpp:70-107`). É efeito do fallback global preexistente,
  não mecanismo novo deixado pelo placeholder. A revisão dos serviços substitutos
  permanece separada, na seção 1; este item não a aprova novamente.

- **[D] `bbe242c` — mecânico, correção do endereço do servidor falso.** O endpoint
  deixa de ser wildcard IPv4 e passa a 127.0.0.1, ainda com porta efêmera. GetHost()
  devolve o endereço de bind e é usado diretamente pelo cliente do teste
  (`src/tests/input_common/calibration_configuration_job.cpp:21-38,117-118`). Além
  de tornar o destino concreto, o bind restringe o recebimento à interface loopback;
  isso é coerente com um servidor falso local, não mudança no UDP de produção.
  Payload, callback, timeout, cinco asserções finais e seleção oculta [.][udp-local]
  não mudaram (`:95-140`). O comentário retira a hipótese de firewall e mantém a
  confirmação Windows pendente. A leitura não comprova comportamento da pilha Windows
  nem execução posterior desse teste. Nenhuma ampliação para interface externa.

- **[D] `02abcbc` — mecânico, uniformização do status de erro já recusado.** No
  build preliminar falho, troca sys.exit(texto), status 1, por mensagem em stderr e
  status 2; a recusa antes dos mutantes já existia. O mesmo ajuste alcança o caso de
  build sem objetos, além do erro de compilação, e corrige a instrução obsoleta no
  docstring. No dev atual os dois ramos continuam antes de header_mutants.main
  (`tools/native-shader-harness/ir_mutants.py:58-74`); o wrapper usa exec, sem
  converter o status (`ir_mutants.sh`). Não muda seleção de casos, classificação de
  kills, mutações, objetos compilados ou resultado de uma rodada válida. Não confundir
  status 2 de ferramenta com teste derrubado. A nota antiga “run ir_suite.sh first”
  ainda existe no comentário do wrapper; é só documentação desatualizada, pois o
  Python já executa o build. Não há sucesso fictício introduzido por este delta.

**Verificação:** somente leitura dos quatro diffs, AGENTS 2 atual e caminhos acima;
busca de classe/registro residual do placeholder e diff de sua remoção em d4798f2.
Nenhuma suspeita concreta que pedisse teste profundo; nenhum build, harness, sonda,
mutante, sanitizer, UDP, MSVC, jogo ou A/B executado. `git diff --check` documental
limpo. Não se atribuem a esta revisão validações Windows ou medidas históricas.

## 6. Deltas, S9 famílias 1–3 e O1g — revisão sobre `9d03166`

Revisor, 2026-11-08. `git fetch origin dev` trouxe `9d03166`; branch local `dev` criado nessa base,
árvore inicialmente limpa. Pedido do usuário prevalece sobre o SHA antigo no cabeçalho do pedido
`review-request-2026-11-08b.md`. Lotes lidos na ordem pedida, com os relatos de cada entrega e código
adjacente. Verificado abaixo significa leitura, salvo a sonda explicitamente descrita. Não houve correção
de produção nesta revisão. 7.5.11 e famílias restantes de S9 continuam fora do recorte.

**Veredito por lote:**

| Lote | Parecer |
| --- | --- |
| 1: `ce076b7`, `f9c8d98`, `120cd5f`, `6f6c25b` e relatos | Aprovado por leitura; S5 B2, S3 B1, O1c B1/B2 encerrados. Gates de integração anteriores permanecem. |
| 2: `9b00ca8`, `3195874`, `37381db`, `852f0f9`, `7c0f97d` | Famílias 1/2 aprovadas por leitura; família 3 ajustar por S9-B1 abaixo. |
| 3: `5849f24`, `1f9ee8c`, `c364262` | Backend/pacote aprovados por leitura com limites; testes ajustar por O1g-B1 abaixo. Não libera mudança de padrão. |

### Todos os bloqueantes desta rodada

- **[B] S9-B1 — ALD multicomponente perde consecutividade ao atravessar quartets de sombra.**
  A entrada nova de `register_pressure.h:57-58` admite ALD de 1–4 componentes. O helper marca cada grupo
  em `:80-87`, empresta quartets independentemente, em ordem decrescente (`:90-107`), mas reescreve só
  a base do operando (`:110-115`). O consumidor ALD em `lower_to_maxwell.h:2729-2753` emite uma faixa
  consecutiva a partir dessa base. Não há guarda de alinhamento ou de continuidade entre grupos.

  Contraexemplo confirmado pela sonda dirigida GCC 14.2/O2, sem alterar produção: UIMAD UR16 = UR4*5
  baixa a reserva para R200; em seguida, `ffcf7321 000100c4 00000400 00000000`, ALD de dois componentes
  em R207:R208, vértice R196, e EXIT. `LowerToMaxwell(..., allow_register_spills=true)` **aceita**.
  Como R196 está em uso, o grupo R204–207 vai para R192–195 e R208–211 vai para R188–191. A emissão
  real contém **ALD R195:R196**, não R195:R188. Com atributos distintos 0xa040/0xa041, a execução
  estreita das cópias emitidas e do ALD deixa sombra R207=0xa040, R208=0x27e0 (valor antigo, deveria
  0xa041), e ainda sobrescreve o vértice nativo R196 de 0xc4 para 0xa041. O sufixo não restaura R196:
  ele era fonte, não quarteto emprestado. Controle R244:R245 com o mesmo vértice passa. A mesma sonda
  com `register_pressure.h` do pai de `7c0f97d` recusa ambos por `native register shadowing mode`.
  Portanto é aceite incorreto introduzido pela família 3, não regressão demonstrada em shader antes aceito.

  **Para encerrar:** toda faixa ALD aceita deve preservar cada componente e todas as fontes ao atravessar
  grupos; combinações sem suporte devem ser recusadas explicitamente. Teste de valor no IR para a borda,
  com componentes distintos e um operando impedindo o primeiro empréstimo, sensível à perda de continuidade;
  manter o caso dentro de um grupo. Conferir também 3/4 componentes. A escolha do mecanismo fica com a
  implementação. A sonda não é execução do frontend IR, SPIR-V, Vulkan ou shader real do jogo.

- **[B] O1g-B1 — testes globais exigem capacidades exclusivas do pacote novo em configurações preservadas.**
  `native_av1.cpp:102-106` exige abertura de libdav1d e `:131-135` exige hardware para os três codecs VIC.
  Ambos entram incondicionalmente em `tests` (`src/tests/CMakeLists.txt:41`). Porém a seleção nova só vale
  para bundled MSVC/Linux amd64 (`externals/ffmpeg/CMakeLists.txt:184-188`); o projeto conserva pacotes
  anteriores, FFmpeg de sistema e o build externo. Neste último, `--disable-everything` seguido só de
  `--enable-decoder=h264/vp8/vp9` (`:269-276`) **não constrói dav1d**; hardware também depende dos pacotes
  de desenvolvimento detectados. Nesse build suportado, com `YUZU_TESTS=ON`, o teste novo necessariamente
  falha em IsOpen embora a produção cumpra o contrato ao abrir gav1/fazer fallback. O teste de hw configura
  uma segunda exigência que o CMake não faz para esses builds. Evidência estática; não foi reconstruído FFmpeg.

  **Para encerrar:** vincular a exigência de dav1d e das capacidades do pacote à configuração em que elas
  são prometidas. Manter erro de pacote faltante como falha quando o Takoroka foi selecionado; não converter
  sua ausência em skip genérico que esconda regressão do pacote. Configurações que admitem ausência devem
  conferir recusa com motivo/fallback e não ganhar falha normativa por isso. Não se pede mudar os outros
  pacotes, ampliar o porte nem alterar h264/VIC de produção.

### Lote 1 — encerramento dos quatro deltas

- **S5 B2 encerrado.** `ce076b7`/relato `d951724`, `native-shader-gaps.md` S5.2: o caso novo exercita
  primeira passada recusada, floor necessário e resultado parcial vazio, depois executa o IR da tradução
  refeita. UR16/UR32, UR16/UR48, UR32/UR48, com/sem spills, resultado uniforme 26 antes/depois do acesso
  nativo, fontes preservadas, resultado nativo independente e restauração dos baixos. Os mutantes retiram
  separadamente retry e sufixo. A retirada da alegação de scan completo está registrada. Não mudou produção.
  Relatos 3/1062, regressão 53/19830, puro 3/61 e 2 kills/controle 0/19 conferidos, não reexecutados.
- **S3 B1 encerrado.** `f9c8d98`/`337eca9`, S3.2: em `lower_to_maxwell.h:949-973`, ambas as metades
  são mapeadas do par uniforme original para 0x8a5; UR63 lê RZ e seu resultado é descartado em scratch
  R240. A soma/carry continua calculada. Formas vetoriais continuam usando `c+1`/`target+1`; seus limites
  de aceitação não alcançam a nova exceção RZ. Teste IR contamina R183 e RZ, cobre origem/destino UR62,
  alias, overflow e spills, e conserva fontes. Dois mutantes restauram os erros independentemente.
  Relatos 4/3325, 54/20216, 6/549064, 3/61, controle 0/20 e dois kills apenas lidos.
- **O1c B1 encerrado.** `120cd5f`/`0f074c7`, O1c.2: o filho conserva `shared_from_this()` do pai;
  a base real é `enable_shared_from_this<SessionRequestHandler>` (`hle_ipc.h:64`), e PushIpcInterface
  cria o filho por make_shared. Lista possui estado, não filhos IPC: não fecha ciclo. O corpo do destrutor
  do filho retira estado/fecha eventos/output sob list.mutex; o membro user_session é destruído depois
  que esse escopo já liberou a trava. Só então a última retenção do pai pode esperar UnscheduleEvent.
  Timer e intervalo preservados. Ordem normal em `core.cpp:453-463` continua serviços → eventos → áudio.
  Fakes incluem o serviço completo; cobrem filho criado/aberto, pai fechado, attach posterior, progresso,
  eventos, dois filhos, último filho e duas emulações. Não modelam concorrência/IPC/kernel/sink reais.
  Relato ring 13/56 ×6, lifecycle 2/106 ×6 e 3 kills/controle 0/2 coerente; não repetido.
- **O1c B2 encerrado.** `6f6c25b`/`e7d3710`, O1c.3 e `coder-o1c-b2-mutants.md`: wrapper exec chama
  header_mutants/catch2_executor comuns, intactos. Compile/enumeração/protocolo/fatal/exceção não são kill;
  baseline exige casos e zero falhas, controles são executados. Mono tem sample sentinela e o mutante de
  não finitos substitui por 0.5 antes da conversão: as mortes relatadas não dependem daqueles UBs anteriores.
  Bloco de nome longo inicializado. Tabela tem 20 mutações/21 combinações, controle 0/13 e 260 execuções
  mutantes, compatível com o relato. Não houve suspeita no executor compartilhado que justificasse repeti-lo.

### Lote 2 — respostas às perguntas e deixas

- **[D] Família 1 verifica valor, não só bits.** A máquina de teste recebe IR do lowering/decoder/tradutor
  reais; o esperado usa comparação dos operandos e predicados anteriores, antes de executar. Seis comparações,
  sinal, AND/OR/XOR, acumulador negado/PT, segundo destino, máscaras dos sete predicados e operandos distintos
  protegem resultado e preservação. A palavra real usa RZ/UR7; as demais variantes usam R1/R2 distinguíveis.
  Temporário exclui destinos, low, acumulador e guarda; há no máximo cinco índices proibidos para sete
  predicados graváveis. P2R/R2P incondicionais preservam esse predicado, comparações/PSETP mantêm a guarda.
  O caso dirigido adicional executa guarda P3/!P3/PT e um mutante remove a guarda do PSETP.
- **[D] Recusas continuam verificáveis.** Os negativos antigos agora usam combine=3 (`native_shader.cpp:3159`,
  `:7860`), em vez das formas deliberadamente aceitas; o segundo conserva a recusa adjacente do caminho
  ordenado simples. A nova ramificação recusa também compare=0/7. Esses dois extremos novos foram conferidos
  por leitura, não têm negativo novo dedicado. Não atribuir a combine=3 cobertura de todas as palavras inválidas.
- **[D] Família 2:** teste do IR usa a palavra real, entradas positivas/negativas/zero, -x e -|x| distinguíveis,
  fonte preservada e bit 61 recusado. O mask novo só abre bit 63 no registrador não-half; formas já aceitas
  mantêm a materialização anterior. Os três mutantes cobrem negação, troca abs/neg e máscara aberta.
- **[D] Família 3 respeita a reserva para operandos escalares e o ALD dentro de um grupo**, usando o helper
  comum e floor R200 no teste. Porém os oito exemplos têm destinos altos e fontes baixas; não provam fontes
  altas/alias nem ALD atravessando grupos (S9-B1). A promessa de 1–4 componentes supera o exemplo de dois.
  A tabela aceita fontes altas também: ampliar a prova dessas formas no delta, sem precisar importar formas novas.
- **[D] Nenhuma mudança de tradução de programa anteriormente aceito foi identificada no S9.** Família 1
  entra exatamente nas combinações antes recusadas; família 2 só modifica o bit antes proibido; família 3
  só alcança PrepareRegisterPressure em opcodes cujo default antes era invalid. Fora desses caminhos o
  lowering permanece igual. O B1 é uma nova aceitação errada. A comparação relatada de 293 casos anteriores
  que passam, mais quatro novos, conserva os valores antigos; seis casos com símbolos ausentes são falhas
  do link parcial nos dois lados, não casos aprovados. As duas alterações de negativos não retiram checks
  dos valores antes aceitos. Isto não equivale a equivalência de imagens SPIR-V/GPU de todos os jogos.
- **[D] Alcance do efeito conhecido:** S9.1 registra 135 programas, aceitação 0→0→1→1 e deslocamentos das
  primeiras recusas; não é prova de tradução correta. Não baixei/reexecutei o dump ou o fork: nenhuma suspeita
  nas contagens justificava essa bateria. Ganho/cura visual não demonstrados; recorte das outras famílias
  e buffer cache fora do porte está explicitado, não recebeu aceite nesta revisão.

### Lote 3 — caminho padrão, erros, donos e compatibilidade

- **[D] Padrão gav1 preservado por leitura.** `native_video_decoder.cpp:343-370` mantém Init threads=4
  e o corpo antigo DecodeAv1. Entram leitura/parser/log e consulta de nvdec na abertura, escolha de ponteiro
  em DecodeAv1/ResetAv1/Initialized e novo membro/reset. Não há promessa de custo zero. A chave está em
  env-switches.md com destino de remoção após o A/B; inválida tem erro visível e efetivo gav1.
- **[D] Fallback só na abertura.** Só InitializeAv1 constrói o substituto gav1 se a abertura FFmpeg falha.
  Falha em send/receive/layout/stamp, ou mais de uma imagem por input, retorna erro por DecodeAv1
  (`:384-388`) para decode_error no worker. Nem Flush/Stop/reset troca de backend. get_format pode falhar
  apenas no primeiro pacote; isso já é erro de decode, sem fallback, consistente com o limite da abertura.
- **[D] Lifetime conferido.** Pacote próprio/padded e opaque_ref Stamp são entregues por send_packet;
  refs FFmpeg retêm os dados necessários após av_packet_free. Receive copia pixels e Stamp antes de liberar
  AVFrames. Download hardware copia propriedades com av_frame_copy_props antes dessa leitura; planos do
  resultado são vetores próprios, depois movidos para DecodedFrame. Frame/contexto não escapam para IPC.
  Reset destrói o backend após join; Flush/Stop seguram QuiesceAv1Decoding, depois de decode_busy=false,
  antes de avcodec_flush_buffers. Não introduz outro dono do conversor nem aumenta MaximumDecodedAhead.
  Isso é conferência da integração, não ensaio de shutdown concorrente.
- **[D] Testes de pixels são relevantes:** vídeo sintético com bytes distintos por plano/quadro, IDs e timestamps,
  EOS/reset/reinício/erro; helper cobre strides positivos/negativos, padding, NV12, dimensões ímpares e recusa
  sem publicar parcial. Relato 6/227 ×6 e oito kills/nove combinações lido junto dos padrões versionados;
  sem nova execução de FFmpeg, mutantes ou sanitizers nesta revisão. Esses casos não executam o serviço IPC.
- **[D] Pacote/VIC:** troca é global mesmo com chave ausente. h264/VP8/VP9, HardwareContext e wrappers
  existentes não foram editados; presença de codecs/hw configs é condição necessária, não decodificação
  real h264 nem equivalência de saída/custo. Checksums, símbolos Windows e enumeração Linux são evidência
  recebida do codador. Primeiro link/MSVC e vídeos reais permanecem gates; O1g-B1 não contesta o pacote
  amd64 nem pede trocar o backend padrão. AV1 GPU não está demonstrado nesse pacote: fallback gav1 não
  é terceiro braço medido, e o teste condicional de GPU pode passar sem executar pixels em hardware.

### Verificação e retorno

Sonda excepcional motivada **antes de executar** pela possível perda de continuidade do ALD entre quartets.
Duas compilações GCC 14.2/O2: árvore revista e controle com apenas register_pressure.h do pai de `7c0f97d`.
Dois exemplos em cada: atual aceita ambos (um correto e um incorreto), pai recusa ambos. Na árvore atual,
foram interpretadas exclusivamente as cópias de banco e o ALD do intervalo realmente emitido entre os
source_instruction_offsets; não se reconstruiu uma emissão ideal. As três palavras do contraexemplo:
`041078a4 00000005 0f8e023f 00000000`; `ffcf7321 000100c4 00000400 00000000`;
`0000794d 00000000 03800000 00000000`. Rascunhos locais em `/workspace/work/review-9d03166`, fora do git.
A ausência de dav1d no build externo é consequência direta dos argumentos configure, sem teste profundo novo.

Não reexecutados harnesses completos, mutantes, sanitizers, diferencial, download de pacotes, MSVC,
Vulkan, jogos ou A/B. Contagens dos relatos não foram apresentadas como medição independente. Sem
suspeita nos deltas do lote 1, não se repetiram suas baterias. `git diff --check` documental limpo.

**Windows, consolidado após os ajustes:** build/link MSVC; `tests.exe [native-shader]`, `[nx2-audio]` e
`[native-av1]`; pai/filhos IPC e encerramento com timer/sink reais; S3/S5/S9 no Ocarina e abertura/trecho
curto de FE/Bananza/Pokopia pelos gates já definidos. O1g: vídeos Ocarina/Bananza, h264/VIC do FE, cores,
EOS/Flush/Stop/reabrir/encerrar. A/B de decode ms e FrameStats no mesmo build para decidir padrão:
A/B/B/A gav1 versus dav1d; braço GPU só conta se log disser backend hardware efetivo. Não é preciso novo
A/B só para corrigir testes/recusa ALD. Não se declara cura da metade preta ou ganho de desempenho.

**Retorno só dos deltas S9-B1 e O1g-B1 e do que eles tocarem**, com relatos atualizados. Lote 1 e famílias
1/2 não devem ser reabertos sem novo gatilho. Manter padrão gav1 e as pendências Windows separadas do
aceite estático dos mecanismos.


## 7. Rodada sobre `f313866`: 7.9, S9-B1, O1g-B1 e S7.1

**Todos os bloqueantes da rodada:** 7.9-B1/B2 em `gpu-contract-inventory.md` 7.9.1 e S7-B1 abaixo.
Sem mudança de produção. Revisão restrita aos deltas pedidos e aos caminhos adjacentes necessários.

**S9-B1 encerrado por leitura** (`b1a32f1`, relato `8ff7d15` S9.2). A guarda em
`register_pressure.h:84–93` recusa faixas de 2/3/4 componentes atravessando quartets quando alguma parte
precisa de sombra, antes de gerar cópias/remapear só o primeiro registrador. Controle inteiramente abaixo
da reserva continua aceito; testes verificam componentes distintos e preservação dos baixos. As cinco
recusas e controle abaixo da reserva distinguem as duas mutações relatadas. Nenhum novo [B] identificado.
As 1237 asserções, 297→298 casos e diferencial de 220 programas são relato conferido, não reexecução.
A recusa explícita é a solução entregue, sem exigir alocador contíguo. Não reabertas famílias 1/2.

**O1g-B1 encerrado por leitura** (`8a46981`, S9.2). A variável sai do subdiretório ffmpeg para externals,
de lá para a raiz e chega ao alvo tests; o pacote AV1 mantém exigências duras, outros builds admitem
capacidade ausente com erro explícito. **[D]** Sem macro, até um decoder aberto deixa de executar CheckClip;
seria útil conservar a verificação funcional quando a capacidade existe. Isso não invalida o requisito
anterior, que exigia compatibilidade dos builds sem a capacidade. CMake/configuração e FFmpeg reais não
foram executados pelo codador nessa entrega nem pelo revisor: os stubs não validam pacote/link/decode.
Permanecem os gates Windows de O1g.1, padrão gav1 e A/B condicionado ao backend efetivo.

**S7.1 (`615b5cc`): ajustar a evidência da ferramenta.**

- **[B] S7-B1 — o oráculo aceita valores nos endereços errados.** Em
  `tools/native-s7-probe/s7_probe.cpp:258–285`, `addr_of` é um stub sem uso; got_addr só é impresso para
  duas lanes. Cada want procura qualquer valor igual nos primeiros quatro stores, sem consumir o match,
  sem exigir n==4 e sem rejeitar stores extras. Permutar os quatro valores entre endereços passa; valores
  esperados repetidos podem reutilizar um único match. Isso não sustenta a afirmação S7.1 de 128 palavras
  de saída corretas nem de ponteiros conferidos pelo executor: justamente a cadeia de endereço está sob
  investigação. **Para encerrar:** comparar endereço e valor por lane/saída contra aritmética independente,
  conferir cardinalidade e ausência de extras/colisões, com entradas distinguíveis; mostrar que permutar
  destinos e omitir/duplicar store derruba a checagem. Corrigir o grau do relato anterior até essa execução.
  Não pede reabrir a causa do sintoma em O0.13.10, que tem evidência independente do usuário.

**[D] Robustez da sonda.** `LoadBin` não valida abertura/tamanho; offsets são indexados sem conferir o dump.
S7_FROM, S7_N e S7_STEP passam getenv direto a strtoul, inclusive N/STEP antes do ramo S7_LIST; a receita
com só S7_LIST pode falhar, e STEP=0 pode não progredir. Validar precondições com erro legível ajuda a
reproduzir a investigação. Os limites de warp única, dados sintéticos, controle de fluxo não executado e
arredondamento FP16 já estão declarados corretamente; não chamar o sweep de execução geral do programa.
O sumário imprime fetches/lane0 mas acumula todas as lanes; corrigir o rótulo. Nenhum desses limites prova
correção global da tradução. A causa da faixa permanece o binding, com o fallback do jogo ainda hipótese.

**Verificação independente:** leitura dos diffs/relatos, CMake, remapeamento de registradores, binding/cache,
limite Vulkan e código da sonda. Suspeita concreta: matcher ignora destinos e reutiliza matches. Reprodução
superficial em Python da lógica do matcher: permutação [4,3,2,1] para [1,2,3,4] passa 4/4; quinto store
extra também passa 4/4. Não é execução IR nem mutação do lowering. Sem dumps nesta sessão; sem reexecutar
sonda S7, harnesses, sanitizers, mutantes, pacotes, MSVC/Vulkan, jogo ou A/B. Diff check antes do commit.
