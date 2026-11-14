# Pedido em aberto ao revisor

Pedidos em aberto (2026-11-12, planejador). Já voltaram: S15.45 (desenho dos passos 5 a 8 do B4, fechado pelo planejador em S15.48) e S15.46 (S15-D18 e passo 4, aprovados). As quatro peças anteriores (Perf-B1, B5, delta do B4, passos 1 a 3 do B4) voltaram
aprovadas em `26a7352` (`perf-ledger.md` 3 item 9; `native-shader-gaps.md` S15.39 a S15.41).

1. **`tools/logs-index/logs_index.py`, revisão de lote (classe mecânica; nunca passou pelo revisor):** `c070aad`
   (criação), `91f9bc5`, `ddd714c`, `e9b815f` e a parte de `logs_index.py` em `bc77d94` e `8c7948b`. O que conferir: que
   cada regra de `docs/logs/README.md` dita como falha seja de fato falha no `--check` (e as de aviso, aviso); que nada seja
   aceito em silêncio (`AGENTS.md` 5.1: arquivo quebrado, duplicata, pasta sem linha, partida que nenhum doc cita); que os
   números do `INDEX.md` saiam do log e não de nome de arquivo. Relatos de execução na `validation-log.md`, linhas
   "(docs e ferramenta)" de 2026-11-12. Sem pressa.

2. **CQ2 e CQ1, redesenhos de desempenho (planejador, 2026-11-12):** `gpu-contract-inventory.md` 7.9.35 (o binding de storage
   guarda a chave e o resultado em vez de recalcular por draw; localizada) e 7.10.34 (o alarme de faixa descartada sem
   trava e sem conferir duas vezes a mesma lista; contrato, por causa das threads). Levantamento e medida do perfil em
   `perf-ledger.md` 9. Podem ir ao codador no mesmo lote do B4.
   Acréscimo: `perf-ledger.md` 9.1 (o caminho quente inteiro) traz CQ4 (`IsRegionGpuModified`: 830 mil consultas/s, 98,6%
   negativas, numa árvore) e CQ2b (a regra do CQ2 para uniform, vértice e índice). CQ4 e CQ1b propõem a mesma estrutura (mapa
   de páginas na frente de um conjunto exato): vale olhar se o desenho do CQ1 deve nascer como essa classe comum. Os
   desenhos de CQ4 e CQ2b vêm depois do parecer de CQ1 e CQ2.
   **Atenção no CQ2:** o item 11 de `perf-ledger.md` 6 (Fritchii `19c35831`, memo de binding de constant e storage) é o
   mesmo mecanismo e o rascunho não o leu (nota no começo de 7.9.35). O planejador completa a leitura; o parecer pode
   esperar por ela.

3. **Lote mecânico do planejador (2026-11-12, noite), revisão agrupada:** `0edacc7` (os seis `switch` sobre o estágio
   com `Task` e `Mesh`: o build do usuário quebrava por `C4062`; conferir que o comportamento antigo se mantém e que
   nenhum `switch` sobre `Shader::Stage` ficou sem os dois) e `94b8728` (os 76 emissores SPIR-V "not implemented" com o
   nome da função; o erro do pipeline de compute com `unique_hash` e o hash da chave). Relatos na `validation-log.md`,
   linhas de 2026-11-12 desses commits. Sem pressa; não bloqueia o B4.
4. **Fechamento S15.48 (só conferência no diff do B4, sem rodada própria):** o planejador incorporou S15-B5, D19, D21 e
   D22 como o parecer propôs e decidiu S15-D20 pelo clamp da referência, com contador. A revisão do diff dos passos 5 a 8
   confere a fidelidade a S15.48.

5. **Computes recusados (codador, 2026-11-12):** diff `ab07f18..c9cc7f3`, relato S15.50, decisões do planejador em S15.51.
   Ponto a olhar além do diff: S15-I1 (a palavra alta `0x3F800000` do endereço do atômico de float sugere operando trocado no
   lowering; se for, o porte de `c9cc7f3` cobre um sintoma).

6. **CQ1, delta (planejador, 2026-11-12):** `gpu-contract-inventory.md` 7.10.35 fecha 7.10-B8 e 7.10-B9 com as formas
   do parecer e decide 7.10-D7 a D11. O CQ2 voltou para o planejador (7.9.36). As decisões sobre os pareceres do B4 e dos
   computes estão em `native-shader-gaps.md` S15.52 (o delta do B4 volta como diff do codador).

7. **Deltas do codador (2026-11-12 e 13):** S15.55 (`b6a8d57..14902c4`: S15-B7 na fase certa, S15-I3, S15-B6 e as deixas do
   B4) e S15.56 (`471d97c..2171939`: Smell-D6, D7 e D12, S15-D33, o lote de falhas silenciosas). Decisões do planejador em
   S15.57. Volta só o que S15-B6 e S15-B7 pediam, mais o diff novo.

8. **Desenhos curtos de desempenho CQ3, CQ4 e CQ5** (`perf-ledger.md` 9.2; planejador, 2026-11-13). O codador os pega no
   item 7 do lote S15.59 depois do parecer. Olhar em especial: o CQ4 como classe com a interface do `RangeSet` (os onze
   pontos de `buffer_cache.h` não mudam) e o custo do `Subtract` por página.

9. **Plano S16, paridade de shaders com o Fritchii em estrutura nova** (`native-shader-gaps.md` S16; planejador,
   2026-11-13). Olhar: a regra de prova (movimento puro com saída idêntica no zip, nunca junto de mudança), os limites de
   tamanho, o que fica fora (`oot_visual_workaround.h`) e a ordem pela contagem. O desenho curto do `context.h` vem com o
   diff do piloto.
   Ordem revista em S16.2.1 (a reestruturação transversal antes de qualquer forma nova, como a sua seção 5 propôs).

10. **CQ2 refeito (planejador, 2026-11-13):** `gpu-contract-inventory.md` 7.9.37, a partir do memo do Fritchii `4f5c531`,
    responde 7.9-B7 e 7.9-B8 e decide 7.9-D18 a D20. Olhar: o protocolo da geração (P1: subida também na saída, leitor lê
    antes), a chave do memo nativo e o que ficou fora dela, a função única de efeitos (D19), a mudança declarada do uniform
    não mapeado (P4) e o critério que decide P5. Volta como delta de 7.9.36; o item 2 fica só com o CQ1.

11. **Lote curto S15.63 (codador, 2026-11-13):** diff `fc713ed..746db98`, relato S15.65 (patch do item 3, `0x499`/`0x2bf`,
    S15-D34, D38, D40). O `fc713ed` e o `1b8f10a` já rodaram no Windows (S15.64, S15.66); o resto só na nuvem.

12. **C-2 refeito (planejador, 2026-11-13):** `ocarina-walk-design.md` 38, rascunho de porte do Fritchii `bd27dc7` (a frente
    não manda `draw.end` no laço de instância nem `vertex_buffer.first/count` repetidos). Olhar os riscos listados lá
    (frente e trás discordarem sobre o laço) e o teste proposto.
13. **Commits sem revisão da madrugada e da manhã de 2026-11-13:** `native-shader-gaps.md` S15.69, S15.70, S15.73 a S15.77,
    S16.6; `gpu-contract-inventory.md` 7.9.41; `perf-ledger.md` 9.4. Os de código estão marcados no `validation-log.md`.
14. **P-2a (planejador, 2026-11-13):** `ocarina-walk-design.md` 39, o envio da imagem nova pulado quando a cópia de um alias a
    escreve inteira (porte do Fritchii `overwritten_by_copies`, só o ramo de alias, com conferência pelo predicado de D1).
15. **CQ3, delta de Perf-B2 (planejador, 2026-11-13):** `perf-ledger.md` 9.3.1. Volta só o ponto bloqueado.
16. **Auditoria M3, primeira entrega (planejador, 2026-11-13):** `native-shader-gaps.md` S16.16 (levantamento) e S16.17
    (relato), `c0562ae0..8630bc2d`: contadores de H2(a) e H3 e recusa de compute sem subgrupos. Sem revisão do papel
    revisor; o planejador leu o diff e conferiu que o bit de compute do perfil vem direto do dispositivo. Os commits levam a
    linha de atribuição que a sessão do subagente indicou, diferente da dos outros commits do dia.
    Revisão funda do planejador em S16.18 (`d28a1cfe`, `0f684e59`): olhar a medida no zip e a troca de nível da linha de H3.
17. **Porte de M15, a porta da cabana (planejador, 2026-11-13):** `native-shader-gaps.md` S16.20 (achado), S16.20.2 (causa
    raiz) e S16.21 (relato), `03324236` (lowering e `CACHE_VERSION`) e `43938171` (caso oculto com o host do usuário).
    Os três commits subiram ao `origin/dev` junto de um push de documentos do planejador, **antes** de ele ler o diff; a
    leitura veio depois (casos de `PrepareRegisterPressure` conferidos um a um contra a `fritchii-v5.8.4`). Também sem
    revisão: `4ec72aea` (caso oculto para fragmento e vértice, S16.19) e `docs/architecture-plan.md` 12.5.
18. **M17, fase 1: desenho de classe contrato sem revisão do papel revisor (planejador, 2026-11-13):**
    `gpu-contract-inventory.md` 7.9.42 (storage atrás de tabela de ponteiros), com a medida em `native-shader-gaps.md`
    S16.23. O usuário pediu pré-revisão do próprio planejador e avanço; o desenho foi ao codador assim. Olhar primeiro a
    decisão que diverge da referência (declaração estrutural, sem a pergunta de mapeamento na tradução), as limitações
    declaradas (entrada lida da memória do jogo na ligação e do buffer do holder no shader) e o custo por draw.
    Implementado em `a31d5ec1..b7ef48d6` (relato em 7.9.43). O planejador leu o diff do cache de buffers, do passe e do
    backend depois de os commits já estarem no `origin/dev` (subiram com um push de documentos); `buffer_cache.h` e os
    pipelines não compilam na nuvem. Desvios do desenho declarados no relato: 38 programas e não 40; OpenGL com GLSL e
    GLASM fica como antes, sem linha própria; o holder também é declarado sem a pergunta de mapeamento.
19. **Linha unificada do lowering, corrida G e M16 (planejador, 2026-11-13):** `native-shader-gaps.md` S16.26 e S16.27
    (reestruturação integrada), S16.28 e S16.29 (operandos declarados, `Context::Reg`, verificador de vazamento, os
    `[FIX]` de SHFL `0x589`, SUST `0xb9b` e M18), S16.30 e S16.31 (M16: `FoldIMul32`, `FoldHalvesRecombine`). Código de
    emulador lido só pelo planejador; A/B devido antes do `main` (a reestruturação muda a tradução de todo nativo).
20. **Ferramentas do marco (codador, 2026-11-13):** `native-shader-gaps.md` S16.33, diff `62e885bd..4d2b12c0`: a réplica
    do mapeamento do `PipelineCache` no caso oculto (`EDEN_NATIVE_HOST_FACTS`), `tools/host-profile` e
    `tools/dumps/pipeline_cache.py`. Sem código de emulador. Olhar: a fidelidade da réplica (só Vulkan 1.3, só o primeiro
    ramo da arquitetura NVIDIA; o planejador conferiu por amostra `support_float16`, `compute_profile` e o desligamento
    de mesh na AMD); [D] já aberto pelo planejador: trocar o padrão sem variável para os fatos da RTX.
21. **M17, fase 2: desenho de classe contrato fechado só com pré-revisão do planejador, implementado e integrado no
    `dev` (2026-11-14):** `gpu-contract-inventory.md` 7.9.44 (rascunho), 7.9.45 (medida), 7.9.46 (fechado), 7.9.48 (ajuste
    depois do relato da etapa A: só base imediata cria array), 7.9.50 (etapa B), relatos 7.9.47, 7.9.49 e 7.9.51, leitura e
    SHAs em 7.9.52. Olhar primeiro: 128 bindings só em compute e só no Vulkan; declaração estrutural sem poda por
    mapeamento e o risco da palavra além do fim do array; o custo do roteamento com 66 a 106 bases; o diff do cache de
    buffers, que a nuvem não compila.
22. **Lote de chaves de bissecção (2026-11-14):** `native-shader-gaps.md` S16.37 (desenho) e S16.38 (relato); políticas
    `alias_copy_upload`, `front_instance_loop`, `buffer_table_depth_compare`. Olhar: que cada modo não padrão reproduz o
    comportamento anterior ao commit citado; nenhuma leitura de política em caminho por draw.
23. **Ordem das escritas de compute no Vulkan (2026-11-14):** `native-shader-gaps.md` S16.43 (evidência), S16.44
    (desenho), S16.45 (relato), S16.46 (leitura do planejador); commits `95fb80f6..d8b71b28`. Olhar: a validade das
    máscaras de cada barreira contra a especificação; se algum leitor de dado escrito por compute fica fora (o achado do
    `BlitImageHelper`, as cópias de download); que `legacy` reproduz o que se gravava antes; o custo por render pass.
24. **Delta de R1-B1 e R5-B1 (2026-11-14), só esses dois pontos:** `architecture-plan.md` 12.6.13 (fechamento do
    planejador) e 12.6.14 (relato); SHAs no `dev` em 12.6.15. R1-B1: `tools/native-shader-harness/fingerprint.sh`,
    `fingerprint.py`, `test_fingerprint.py` e a linha de fecho em `native_shader_captured.cpp`. R5-B1:
    `video_core/health.h`, `NoteProgramHealth`, e `src/tests/video_core/health.cpp`. Um desvio do desenho dito no
    relato: o retorno do Catch2 é o número de asserções falhadas, não de casos.
25. **Deltas de 7.9-B9 e S16-B1 (2026-11-14):** os itens 1 a 23 voltaram no parecer de 2026-11-14
    (`history/reviewer-2026-11-14.md`).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: 7.9-B9 e S16-B1, diff; delta de 7.9-B9 e de S16-B1.
Faixa: `1fff621..a95d044` (`4a07a34` é 7.9-B9, `f3b3b80` é S16-B1, `a95d044` é a impressão digital). Classe: localizada.
Desenho ou fechamento: `gpu-contract-inventory.md` 7.9.54 e `native-shader-gaps.md` S16.48. Relato: 7.9.55 e S16.49; rebase sobre a refatoração e o que foi refeito: 7.9.56.
Já rodou, não repetir: `validation-log.md`, as duas linhas do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Decisão do planejador que vai além do [B], para conferir: a identidade completa vale também para ponteiro direto
    (medida no zip: 0 programas mudam). Não coberto por teste: a propagação do erro em `modes.sh` (só leitura).

26. **Deltas de R1-B2 e S16-B2 (2026-11-14):** o item 25 voltou fechado no parecer estrutural.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: R1-B2 e S16-B2, diff; delta de R1-B2 e de S16-B2.
Faixa: `8b00cd2..d584a97` (`8b7166f` é S16-B2, `d584a97` é R1-B2). Classe: localizada.
Desenho ou fechamento: `architecture-plan.md` 12.8 e `native-shader-gaps.md` S16.51. Relato: 12.9 e S16.52.
Já rodou, não repetir: `validation-log.md`, as duas linhas do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Ditos pelo relato, para conferir: em S16-B2, a ordem "comparar antes de publicar" não é distinguida por nenhum
    caso (com a recusa da colisão no lugar, os 20 passam nas duas ordens): é proteção por leitura. Em R1-B2, a pasta
    `base-ir` do P6 é construída pelo `ir_suite.sh` do commit base; base anterior a esta mudança não grava identidade.
    Cache-B1: decisão do planejador em `architecture-plan.md` 12.8 (fica no backlog; só é lido em placa sem geometry
    shader). Stats-B1: fechamento em `back-thread-split-plan.md` 3.25, correção ainda no codador.

27. **Delta de Stats-B1 (2026-11-14):**

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: Stats-B1, diff; delta de Stats-B1.
Faixa: `8d3ebc1..55f3c98` (`26a2e68` é o código e o harness). Classe: localizada.
Desenho ou fechamento: `back-thread-split-plan.md` 3.25. Relato: 3.26; leitura do planejador e um desvio aceito: 3.27.
Já rodou, não repetir: `validation-log.md`, a linha do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar: o desvio de 3.25 (o esvaziamento avança `image_upload_interval`), a lista dos efeitos de `Report` que não
    são `Take` nem log (3.26) e o macro `LOG_INFO` local, que só o MSVC do usuário compila de verdade.

28. **Deltas de S16-B2 (resto) e de R1-B3, com R1-D1 (2026-11-14):** os itens 26 e 27 voltaram no parecer sobre `d1930fc`.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: S16-B2 e R1-B3, diff; delta de S16-B2 (o mesmo requisito, incompleto) e de R1-B3.
Faixa: `4c1a82d..a4a468e` (`0057505` é S16-B2, `fa788be` é R1-B3, `a4a468e` é R1-D1). Classe: localizada.
Desenho ou fechamento: `native-shader-gaps.md` S16.54 e `architecture-plan.md` 12.11. Relato: S16.55 e 12.12.
Já rodou, não repetir: `validation-log.md`, as três linhas do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Ditos pelo relato, para conferir: em R1-B3, as guardas de carimbo não vazio não têm caso que as exercite sozinhas
    (com a conferência do retorno ligada, a falha do build para o caso antes); em R1-D1 não há caso de teste (chegar ao
    P6 pede repositório com duas bases, Sirit e o build de `native_mesh.cpp`): o trecho foi rodado isolado e o `run.sh`
    não foi executado de ponta a ponta.

29. **Um desenho e uma análise (2026-11-14):**

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: níveis e grupos do relatório de estatísticas, desenho; nova.
Faixa: não há (desenho sem código). Classe: localizada.
Desenho ou fechamento: `back-thread-split-plan.md` 3.29. Relato: não há (desenho).
Já rodou, não repetir: nada rodou; o levantamento das 32 linhas e de quem as lê é relato de subagente, dito no desenho.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar primeiro: a troca de significado do valor `2` (ponto 2); a lista de alarmes e o critério dela (ponto 3); a
    linha de cabeçalho nova, que muda o que o nível completo escreve (ponto 4); o que a ferramenta faz com logs
    antigos (ponto 5); o limitador na linha por quadro do serviço AM (ponto 7).
    **Também, sem rodada própria:** `gpu-contract-inventory.md` 7.9.57, a análise da partida `093557` (a carga do Ocarina
    para ~27 s em cada compute da fase 2 de M17; a hipótese de causa e o que a derrubaria). O desenho do roteamento
    compacto vem depois da partida de confirmação.

30. **Níveis e grupos do relatório de estatísticas, diff (2026-11-14):** o desenho do item 29 foi fechado e implementado
    sem o parecer commitado (a sessão do revisor parou por limite de uso; o usuário mandou seguir). O parecer pode
    cobrir desenho e diff de uma vez.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: níveis e grupos do relatório de estatísticas, desenho e diff; nova.
Faixa: `3e19b3f..4be408d` (10 commits; `22a7234`, a linha do serviço AM, é separável). Classe: localizada.
Desenho ou fechamento: `back-thread-split-plan.md` 3.29 e 3.30. Relato: 3.31; leitura do planejador e SHAs: 3.32.
Já rodou, não repetir: `validation-log.md`, a linha do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

31. **Slot de storage em memória não mapeada, desenho e diff (2026-11-14):** fechado e implementado sem parecer, pela
    ordem do usuário de fechar o `dev`.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: slot de storage não mapeado, desenho e diff; nova.
Faixa: `9fb5ec8..fe4daab` (`c04c456`, `ed81ee8`, `f8a5b2f`). Classe: localizada.
Desenho ou fechamento: `gpu-contract-inventory.md` 7.9.59. Relato: 7.9.60; leitura do planejador e SHAs: 7.9.61.
Já rodou, não repetir: `validation-log.md`, a linha do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar: `Read` passando por `TryRead` (custo para todos os chamadores se o MSVC não expandir a chamada); o caminho
    NVN que passa a contar e avisar; o contador `slot unmapped` incluindo a palavra de tamanho.

32. **Deltas de ferramenta do marco (planejador, 2026-11-14).** É o que falta para o `dev` ir ao `main`.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: delta de S16-B2, Logs-B1/B2 (com Logs-D1) e Stats-D1; só delta.
Faixa: `bc1f6fe..6943464` (`0294abc` S16-B2, `00c2c38` Logs, `9693fde` Stats-D1). Classe: localizada.
Desenho ou fechamento: `native-shader-gaps.md` S16.58; `logs/README.md` Logs.2; `back-thread-split-plan.md` 3.35.
Relato: S16.59; Logs.3; 3.36.
Já rodou, não repetir: `validation-log.md`, a linha do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar: em `frame_numbers`, a linha de dado com frametime vazio só é aceita como a primeira (confere com o escritor
    `CsvText` de `frame_stats.h`?); `.gz` fora do padrão `RUN` lido como log; o texto novo de ausência quando os
    relatórios da janela têm grupos diferentes.

33. **Delta de Logs-B1 e Logs-B3 (planejador, 2026-11-14).** Último [B] antes do `main`.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: delta de Logs-B1 (validação pelo formato) e Logs-B3 (todo CSV da partida); só delta.
Faixa: `a90c74c..12632a8` (`57c2e52` código e teste). Classe: localizada.
Desenho ou fechamento: `logs/README.md` Logs.5 (pedido revisto). Relato: Logs.6.
Já rodou, não repetir: `validation-log.md`, a linha do codador e a do planejador de 2026-11-14 sobre essa faixa.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar: as sondas de Logs.4 (`NaN`/`inf` nas duas colunas, segundo CSV menor quebrado) contra o código novo; o
    acervo real continua com 0 problemas pela regra estrita.

34. **Desenho: command lists escritas pela GPU (planejador, 2026-11-14).** Corrige o chão do Bananza em Fast; classe
    contrato, por isso antes do codador.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: desenho de `gpu-produced-data-plan.md` 15 (rascunho); nova.
Faixa: só docs. Classe: contrato.
Desenho ou fechamento: `gpu-produced-data-plan.md` 15; contexto em 14 e 14.1.
Já rodou, não repetir: nada rodou; a referência está em `xDarkWindx/xLichx` `nx2` `87d84d5` (precisa de `add_repo`) e `docs/reference/fritchii-v5.8.4-4f5c531/`.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar: os pontos de 15.6; se a etapa B como padrão cumpre "rápido e correto" ou se falta algo da referência que a
    torne exata (o `WaitForSyncedWriters` do limite declarado em 15.3).

35. **Delta de CL-B1 a CL-B4 (planejador, 2026-11-14).** Fechamento da etapa 1 do consumidor de command lists.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: delta do desenho de `gpu-produced-data-plan.md` 15; só os quatro [B] e o que o fechamento tocou.
Faixa: só docs. Classe: contrato.
Desenho ou fechamento: `gpu-produced-data-plan.md` 15.8 (substitui 15.2 a 15.4 para o codador); parecer 15.7.
Já rodou, não repetir: nada novo rodou.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar: o corte (passo 2) como resposta a CL-B1, com o grau de hipótese da referência; a composição do passo 4c como
    versão de 4.2; a divisão em etapas, que tira de agora o canal pendente e o staging (CL-B3 e CL-B4 voltam no desenho
    da etapa 2). Para ler o Lichii: `add_repo` de `xDarkWindx/xLichx`, branch `nx2`.

36. **Delta final de CL-B1 e CL-B2 (planejador, 2026-11-14).** A divergência de 15.11 foi decidida pelo usuário (15.12).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: delta de CL-B1 e CL-B2 dentro da decisão de 15.12; não reabre a versão (corte e base), que o usuário decidiu.
Faixa: só docs. Classe: contrato.
Desenho ou fechamento: `gpu-produced-data-plan.md` 15.13 (substitui 15.8); decisão 15.12; parecer 15.10.
Já rodou, não repetir: nada novo rodou.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

    Olhar: se 15.13 cumpre a decisão de 15.12 (proveniência pegajosa, efeitos do passo 3 sem memoização, limites com
    contador, nome da política) e os "fecha quando" de 15.10 que continuam valendo dentro dela.

37. **Delta dos restos de 15.14 (planejador, 2026-11-14).**

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: delta de CL-B2 (proveniência anterior à inscrição) e CL-B1 (quarto limite, decidido pelo usuário).
Faixa: só docs. Classe: contrato.
Desenho ou fechamento: `gpu-produced-data-plan.md` 15.15 (completa 15.13); parecer 15.14.
Já rodou, não repetir: nada novo rodou.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

38. **`tools/docs-check`, revisão de lote (planejador, 2026-11-14; classe localizada: script de validação, nunca passou
    pelo revisor).** `docs_check.py` e `test_docs_check.py`; regras em `AGENTS.md` 10 e `tools/docs-check/README.md`.
    Já rodou, não repetir: 17 testes e 16 mutações derrubadas (`validation-log.md`, linha de 2026-11-14). Olhar: o que
    `--check` deixa passar, e a regra em lote `plan` (o que ela moveu está no commit `f8a66196`).
