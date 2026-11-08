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
