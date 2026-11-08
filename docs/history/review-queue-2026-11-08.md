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
