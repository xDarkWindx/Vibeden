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
