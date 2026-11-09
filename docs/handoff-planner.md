# Handoff do planejador

Estado atual e ponteiros. O histórico (rodadas, revisões, prompts, os anexos A e B) está em
`docs/history/planner-2026-11.md`; consulte só quando uma dúvida concreta pedir.

## 0. Cabeçalho

- Papel: planejador. Seção 2 do `AGENTS.md` revista em 2026-11-08 (rodada única; sem recomendação de modelo). Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`, depois da revisão `637f0d8` da 5.2 e
  da decisão do usuário. Ponteiros atualizados pelo revisor sobre `dfbaec8` (plano 5.20, marco L4 vencido).
- `main` em `12c3db1` (marco do T4.3 mais as duas correções do CI Linux); o `dev` está à frente só com a L4 e docs.

## 1. Estado

- **Ocarina (2026-11-08, `docs/ocarina-plan.md`):** roda e toca; O0.6 (`91e913a`) mostra a abertura com a metade de cima do
  vídeo preta e congeladas ainda presentes. **S4 retirada** (as congeladas não vêm das rejeições). Pedidos abertos ao codador, nesta
  ordem: **S6** (`IADD3` imediato sem cópia de sombra, `native-shader-gaps.md`; única rejeição que sobrou, 6.144 dispatches pulados)
  e **O1e** (A/B de threads do libgav1; decodificação AV1 de 15–29 ms/quadro contra 16,7 de orçamento, hipótese). Falta
  separar a metade preta com o braço `Pai` (`fec2741`). **Atualização (O0.7/O0.8):** o `0x4a4` estava errado (corrigido em `26fa6b2`);
  a metade preta continua e o S6 provavelmente não é a causa (a mesma rejeição já existia no build bom): hipóteses H1–H6 em `ocarina-plan.md`
  O0.8, para o revisor conferir; nada foi alterado. Revisões pendentes juntas (revisor sem cota): O1c, S3/S4, S5, 7.5.11.
- **Marcos vencidos e validados no Windows** (registro no anexo B do histórico):
  - D1, T4.0, T4.1; grão segurado de 4 B como padrão (`bb19cfd`); linha `held_write_grain` (`12e25be`); FrameStats
    (`9554617`, `534c146`); confiabilidade do diagnóstico (`list-diag-design.md` 12); `tools/windows/vibeden.ps1`;
  - T4.2, teste de integração do rastreador com a reordenação (`t4-coherence-fix-plan.md` 10): H1, H2a, H2b e H3
    confirmados no modelo;
  - T4.3, conserto M1/M2 (`t4-coherence-fix-plan.md` 11): MSVC `tests.exe "[upload-reorder]"` 87 casos em `61c20f6`;
    A/B FE e Bananza alternado sem regressão demonstrada.
- **L4 onda 1: marco vencido.** Produção, R1/R2/C4388 e R3 aceitos (5.16–5.20); validações Windows de 5.17
  concluídas. `2bd7419` propaga falha da ação `tests` com log/ambiente preservados e mantém o menu aberto.
- **CI:** `12c3db1` passou nos dois jobs (execução 42410573825: Windows e Linux AppImage). O CI Linux está resolvido.
- **`main` avançado até o `dev`** no marco da L4 (sem merge).
- **Perfis do exemplo enxugados:** as validações já feitas (`pol-*`, `invalid8`, `nostats*`, `diagbad`) ficaram comentadas;
  `grain4` saiu (igual ao `base`); `legacy64` e `blkcmp64` usam `EDEN_POLICY`. O `vibeden.local.psd1` do usuário não muda
  sozinho.

### 1.1 Plano consolidado do que falta (planejador, 2026-11-08, `dev` em `6090990`)

Conferido no código: **S6 não feito** (`0x810` fora de `register_pressure.h`); **S9 só tem as famílias 1–3** (`9b00ca8`,
`3195874`, `37381db`; `852f0f9`; `7c0f97d`) sem relato de entrega nem revisão; **O1g entregue** (`5849f24`, `1f9ee8c`,
`c364262`), padrão `gav1`, Windows pendente; S7 bloqueado (faltam os dumps de `9657d6d`).

| Ordem | Dono | Item | Critério de saída |
| --- | --- | --- | --- |
| 1 | usuário | Build Windows do `dev` atual: `tests.exe "[native-shader]" "[nx2-audio]" "[native-av1]" "[upload-reorder]"`, Ocarina até o título | MSVC compila o que a nuvem não compila (O1c, O1g, K1, A3/A4); contagens batem |
| 2 | usuário | A/B O1g (A gav1, B ffmpeg/Cpu, C ffmpeg/Gpu, `O1g.1`) no vídeo do Ocarina e do Bananza; guardar `logs -Pack` | decode ms/janela, p99, imagem; C deve cair em gav1 com o pacote atual |
| 3 | usuário | Rodar o vídeo do Ocarina com `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` no Bananza (mesmo laço de imagem ociosa) | decide se a chave pode virar política (mudança de padrão, AGENTS 4) |
| 4 | codador A | **S6** (`0x810`/`0x210` em `register_pressure.h`, teste no IR com a palavra do log, mutação) | log do Ocarina sem `native register shadowing mode` |
| 5 | codador A | **S9 famílias restantes**, uma por commit, cada uma com `native-lowering-diff` antes/depois: RED F32 global + shift com sinal, UMax32 global, mínimos de warp com sinal, F2IP U8, shifts de 64 bits, CALL.REL.NOINC, USEL/UPn, UBREV/UFLO/UPOPC; relato S9.1 com os números dos 135 | N de 135 aceitos sobe; FE/Bananza/Pokopia abrem |
| 6 | codador A | Famílias que o S8 lista fora do PR #87: IPA (50), comparação inteira estendida (23), `0x81a` (21), swizzled add (5) | vêm do Eglantine por família, mesmo critério do 5 |
| 7 | revisor | Fila junta: O1c, S3/S4/S5 (deltas), S6, S9 (1–3 e o que vier), 7.5.11, K1/A3/A4 no build, O1g | pareceres no `review-queue` |
| 8 | codador B | 7.5 pesado (7.5.7 + 7.5.9) só depois do revisor aceitar 7.5.11 | — |
| 9 | planejador | **S7/metade preta:** assim que o S6 e o S9 entrarem, nova rodada; se ainda preta, pedir chave temporária que grave também programa traduzido (S7, opção 2) e o dump de `9657d6d`; ou o vídeo no build do Fritchii/Eglantine como referência (O0.12) | primeira divergência (AGENTS 8) |
| 10 | planejador | Depois que o jogo passar do título: O2 (K2, macros >0x1000), O4 (G1 task/mesh só se o corpus mostrar; G2 warp 32; G3 clear/query) | decide pelo log, não por antecipação |

**Atualização (parecer do revisor sobre `9d03166`, `history/review-queue-2026-11-08.md`, `bfb7e65`):** lote 1 (S5 B2, S3 B1, O1c B1/B2)
encerrado; S9 famílias 1/2 aprovadas; O1g backend aprovado. **Dois [B] abertos, ambos conferidos no código pelo planejador:**
S9-B1 (ALD de 2 a 4 componentes atravessando quartets: `register_pressure.h:110-115` reescreve só a base, o consumidor em
`lower_to_maxwell.h:2729-2753` emite faixa consecutiva) e O1g-B1 (`native_av1.cpp:102-106,131-135` exigem dav1d e hw config
em qualquer pacote; `externals/ffmpeg/CMakeLists.txt:184-188,269-276` só promete no Takoroka). Decisão do planejador: S9-B1 se fecha
**recusando** com `valid = false` a faixa de `count > 1` que cruza fronteira de quartet com algum registrador acima da reserva
(aceitação contígua fica para depois); O1g-B1 vincula a exigência a uma definição do CMake posta só quando o pacote AV1 é
selecionado. Prompt ao codador enviado; retorno ao revisor só desses dois deltas. Windows consolidado continua como na lista acima.

**Metade preta (O0.13, 2026-11-08):** bisseção exata pelo usuário, `85d624a` inteira, `1ea4676` preta; o único efeito é aceitar o
`0x4a4`, então os três programas do S7 rodando causam a faixa. Pedido ao usuário: os `.bin` de `user\dump` gravados pelo `85d624a`
(nomes em O0.13). **Recebidos e lidos (O0.13.1, O0.13.2):** a `0x4a4` coincide com o Eglantine; a faixa é só no vídeo; o S7
vai ao codador (prompt com `f5cb965`) depois dos deltas S9-B1/O1g-B1, partindo do que os programas leem e escrevem (E1 layout, E2
coerência, E3 tradução).

**S7 (2026-11-08):** S7.1 sem divergência (`615b5cc`); decisão em `ocarina-plan.md` O0.13.5: pedido **O1h** (pular programa nativo
por hash, diagnóstico; **liberado** em paralelo às capturas, O0.13.7) para saber qual dos três escreve a faixa, antes de qualquer contrato de coerência (E2). Ordem do codador:
deltas S9-B1/O1g-B1 (se ainda abertos), O1h, S6, IPA, `0x81a`, `0xb07` (O0.13.4).

**Metade preta resolvida quanto à causa (O0.13.10):** teto de 8 MiB do binding de ponteiro nativo (`storage_buffer_size.h:17`),
confirmado com 32 MiB no braço Pai. O1h cancelado. **Contrato 7.9 fechado em 7.9.2** (`0425dac`; B1/B2 do parecer `7c008dc` aceitos), para um segundo codador. S7.1 rebaixado (O0.13.11; sonda só volta corrigida). Cena 3D: codador
faz S6 e depois **S10** (`native-shader-gaps.md`: IPA, `0x81a`, `0xb07`, handle uniforme, swizzled add), parando a cada duas famílias.

**S10.1 entregue (2026-11-09):** S6 `bffb524`, IPA `6b10273`, SGXT/`0x81a` `2984bc2`; corpus de 85 programas: aceitos 4 → 22
(referência 68). A IPA mexe no IR comum e no backend SPIR-V (centroid), então muda tradução também em FE/Bananza/Pokopia: pede
revisão localizada com esse foco e conferência visual nos três. Famílias 3–5 (`0xb07`, handle uniforme, swizzled add) esperam a
rodada Windows. 7.9.2 com o codador B.

**2026-11-09, tarde:** 7.9.3 entregue (`4eb1959`, relato `7e728a5`); S10.2 pedido (`62a8f86`): todas as famílias restantes numa entrega,
critério de saída em `native-shader-gaps.md` S10.2. Revisor: diff de S10.1 e 7.9.3 em paralelo. Windows só depois do S10.3, num lote.

**Parecer `f6130ee` (2026-11-09):** SGXT aprovado. [B] S10-B1 (`rescaling_pass.cpp:60,87` perde o centroid de PositionX/Y com escala
de resolução): vai ao codador A **dentro do S10.2**, primeiro commit, por ser o mesmo código. [B] 7.9-C1/C2: decisão em
`gpu-contract-inventory.md` 7.9.5, ao codador B. Revisor recebe só os deltas.

**2026-11-09, noite:** queda do driver ao compilar a cena do Ocarina, provável HMMA inline gigante (O0.15, O0.15.2): **S11 liberado**.
Parecer `a13ac77`: 7.9-C1/C2 encerrados; [B] S10-B1 (segue: segunda SHFL vê `0xDEADBEEF`, afeta Maxwell legado com escala),
S10-B2 (TEX: R19/R20 contra R20/R21), S10-B3 (H_AND na ordem errada) aceitos. Ordem ao codador: S10-B1, S11, S10-B2, S10-B3, uma
entrega com um commit cada.

**S11 em curso sem desenho prévio** (o codador começou antes de `docs/hmma-design.md`, `394b98a`): a revisão do diff do S11 confere contra
o desenho (exatidão pela ordem das somas, HMMA com guarda expandido, subgrupo de 32, sal do tradutor) e o que divergir vira delta.

**Pausa do usuário (2026-11-09, manhã). Estado para retomar:**
- Em curso com codadores: S11 + S10-B1/B2/B3 (tradutor; `hmma-design.md`). Pedidos prontos sem dono ainda: V1 e C1 (`game-notes.md`),
  S12 (`native-shader-gaps.md`, anexar `dump_jogos.zip`).
- Revisão de vídeo inteira decidida pelo usuário: `video-plan.md`. Próximo do planejador: desenho "fim de vídeo e reinício" (V-d, V-e, V-f)
  depois da rodada do Bananza no tutorial (com e sem `EOS_RELEASE_NOW`, `Service.AM:Debug`), e o banco de prova do serviço na nuvem.
- Rodada Windows quando o lote fechar: Ocarina (abertura, floresta, sem queda), Mario Tennis e Kirby (passam do vídeo), StarFox (passa do
  `LDSMAX`), FE/Bananza abrindo; A/B do 7.9 ainda pendente.

**Regras para não sobrepor erros:** S6 e S9 mexem em `lower_to_maxwell.h`/`register_pressure.h`: um codador só nesse
arquivo por vez; O1g (vídeo) e 7.5 (GPU) não tocam nele. Nenhuma chave de O1g/EOS vira padrão sem o A/B do item 2/3.
**Riscos:** (a) S9 sem relato/revisão acumula tradução não validada num tradutor compartilhado: exigir S9.1 antes da
família 4; (b) aceitar ≠ traduzir certo (lição do `0x4a4`): teste com valores que distingam operandos; (c) a metade
preta pode ser shader traduzido errado e não rejeição: o item 9 é o que a mostra.

## 2. Leitura para continuar

`AGENTS.md`; este arquivo; a linha da tarefa em `AGENTS.md` 9. Para a L4: `l4-policy-design.md` 5.14 (contrato), 5.15
(entrega) e 5.16 (revisão).

## 3. Próximos passos, em ordem

**Pausa combinada com o usuário (2026-11-08):** nada novo entra até (a) o codador corrigir o S5 (operando do imediato
no `0x424`, causa provável do roxo e da metade preta, O0.6) e o Windows confirmar, e (b) o revisor voltar e fechar a fila
abaixo, para não sobrepor erros. Se o S5 corrigido não restaurar a abertura, o planejador reverte `1ea4676` e `17f8e3f`
e separa os dois no braço `Pai`.

**Revisões feitas (2026-11-08, `history/review-queue-2026-11-08.md`):** O1c ajustar (B1 lifetime dos streams, B2 runner);
S3 ajustar (B1 par UR62:UR63); S4 aprovado; S5: `0x4a4` corrigido aprovado, reserva ajustar (B2 cobertura); lote mecânico
aprovado. Falta o delta do 7.5 (7.5.11 → 7.5.12).

**Ocarina, metade preta:** a reserva foi descartada (O0.11, braço `ccbfeed` no `tempo`); a causa está nos três shaders que
agora passam do `0x4a4`. O codador recebeu antes os bloqueantes (S5 B2 primeiro); a investigação com os programas
gravados em `user/dump` (O0.11) vai para ele quando o usuário enviar o zip.

**Ocarina, cena do jogo:** S8 (diferencial: nosso tradutor aceita 0 de 135, Eglantine 93, Fritchii 91); S9 pedido
(pacote do PR #87 do Fritchii `c9ebb5c3`, por família). Depois, IPA e o resto do Eglantine.

**Vídeo:** O1g (AV1 pelo FFmpeg com dav1d/hardware, como os forks) pedido a um segundo codador em paralelo com o S9
(`ocarina-plan.md` O1g.0); padrão só muda depois do A/B.

**Depois da fila:** S6 e O1e (codador), o 7.5 pesado quando o revisor aceitar 7.5.11, e a rodada Windows pendente do
K1/A3/A4 (`tests ~[.]`, Bananza `cmd`, A/B FE `cmd` desligado contra `489357f`).

1. **Entregues (2026-11-08):** K1 (`a140e7d`, O1.3) e a correção B1/B2 do A3/A4 (`b1b304d`, 13.19). Pendentes: revisão dos
   dois diffs e o build Windows (testes, Ocarina, Bananza `cmd`, A/B FE `cmd` desligado contra `489357f`).
2. **7.5:** 7.5.9 revisto em 7.5.10 (B1 ordem com publicação cedo; B2 gatilho do progresso); resposta em 7.5.11, delta ao
   revisor. K1 (O1.4) e A3/A4 (13.20) aprovados no diff. O codador
   retoma 7.5.7 + 7.5.9 quando o revisor aceitar. Enquanto isso, o codador faz o S2 (`native-shader-gaps.md` S2.2).
3. **Ocarina:** K1 validado em jogo (O0.2: passou do aborto); agora espera `auddmg:u`, registrado vazio em `dca637e`. O1c entregue
   (`3798531`, `d4798f2`: `auddmg:u` e `audsmx:u` por adaptação própria, O1c.1); **o Ocarina roda** (O0.3); congeladas
   periódicas por shader rejeitado ~500 vezes/s: S3 (`0x8a5`) e S4 (não retraduzir rejeitado) pedidos ao codador.
4. **Codador:** K1 assim que o revisor responder e o desenho fechar (O0.1: o Ocarina aborta com `ResultInvalidEnumValue`,
   o erro do tipo 3), interrompendo o A3/A4 num ponto de commit; depois volta ao A3/A4 e então o 7.5 pesado.
5. Ocarina O2/O4 conforme o O0; depois a primeira fatia da pipeline (`architecture-plan.md` 5.2.2, item 4).
6. Ensaios LTO/SMT continuam adiados para os ajustes finais (decisão do usuário).

## 4. Proposta do usuário (2026-11-07): decidida, ver `architecture-plan.md` 5.2

Reimplementar a thread de trás, o gargalo do FE, logo depois da arquitetura básica funcional, incluindo os locks dos
caches. Fatos que a decisão precisa usar (graus nos docs citados):
- O FE é limitado pela trás: 10,85 µs por draw, ~83% ocupada, ~3.740 draws por quadro, 20,5 FPS; para 30 FPS, −28%
  de trabalho por quadro (medido, seção 5 abaixo e `back-thread-split-plan.md`, resumo).
- Locks (medido no eden-fefw, 1.12, `back-thread-split-plan.md` 3.8 e 3.13): o lock do draw fica seguro 44-47% do
  tempo; esperar e soltar custam ~7% da trás; ~135-140 mil `OnCPUWrite`/s das threads do jogo pegam o
  `buffer_cache.mutex`. A revisão 5.2 corrigiu "só para consultar": há também alteração de rastreio e invalidações.
  Pegar o lock antes (F) só mudou o custo de lugar. O item L nunca foi medido. Os números são de antes do Vibeden:
  refazer com `EDEN_BACK_THREAD_STATS=1`.
- Nenhuma opção estrutural sozinha leva o pior ponto a 30 (`back-thread-phase3-design.md` 5); B exige o pacote de draw
  com registradores **e** memória por posição do consumidor (`future-optimizations-plan.md` 2), que é o contrato que o
  protótipo 13.2 começa.
- `architecture-plan.md` 6 agora preserva split/dono nas primeiras fatias e remete à 5.2 para a substituição gradual,
  condicionada aos contratos; o desenho da troca de dono continua aberto.
- **Complemento do usuário (2026-11-07):** a pipeline reescrita deve ficar desacoplada da arquitetura e do código
  legados, depois de tudo testado. Leitura do planejador, a discutir: desacoplar do código legado, não dos contratos
  (`architecture-plan.md` 2.2 e 2.3); o caminho novo convive com o antigo, escolhido por política da L4. A revisão
  5.2 aceita o legado como referência diferencial, com testes independentes para os defeitos conhecidos; ele não
  é prova de correção. Critérios para retirar cada fatia em 5.2.2.
- **Ferramenta candidata:** o servidor de depuração do Eglantine (`docs/nx2/debug-mcp.md` no `nx2`, porte do Lichii
  #111/#184; `future-optimizations-plan.md` 9). A captura de frame com manifesto e o profiler por amostragem da `GPUBack`
  serviriam de evidência diferencial e medida para a reescrita. O Vibeden não tem nenhuma das peças (conferido por
  grep). Perfil pode começar com ferramentas existentes; captura que altera sincronização é item de contrato.

## 5. Decisões vigentes

| Decisão | Evidência | O que a derrubaria | Fonte |
| --- | --- | --- | --- |
| Grão segurado de 4 B como padrão; 64 B por `EDEN_DIRTY_GRAIN=64` | FE −0,3% em draws/s; tempo da trás por draw: FE +0,2%, Bananza +1,6%, Pokopia +1,1%; FPS igual; `blkcmp` a 4 B sem faixa em risco nos dois jogos | perda acima de 5% num jogo; perda de bytes a 4 B | `history/planner-2026-11.md` 4.1 |
| O 4 B é mitigação, não coerência exata | G abaixo de 4 B ou desalinhado continua; `blkcmp` amostra 1/8 e tem `notice_overflow` alto | — | `t4-coherence-fix-plan.md` 4.1 |
| Para levar o padrão além do `dev` com afirmação de custo no Bananza, falta um método que resolva 5% em draws/s | variação de 4,7% a 15,7% entre rodadas iguais | o tempo por draw já resolve a trás; falta o custo do escritor | idem |
| D1, T4.0, T4.1 sempre ligados | correções de bug e UB; harness; A/B | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | solução genérica | `history/planner-2026-11.md`, Anexo A 7.4 |
| Medir em `Release`, nos dois braços | `RelWithDebInfo` fica fora das opções do projeto (`/Ob1`, link incremental) e usa outro `sirit` | — | `src/CMakeLists.txt:139-148`, `CMakeLists.txt:235` |
| Rumo depois da L4: base por caminho, A3/A4 juntos num consumidor real, pacote de draw na mesma thread antes de concorrência; filtro de páginas e servidor de depuração completo opcionais; HLE de macro por identidade do programa, com equivalência de efeitos | revisão `637f0d8`, premissas conferidas no código, decisão do usuário | perfil novo com o limite fora da trás; ensaio B1/B2 que mude a meta | `architecture-plan.md` 5.2 |
| Fluxo por efeito da mudança e lotes | acordo com usuário e revisor | — | `AGENTS.md` 2 |
| Testar só com algo a ver, chance real de erro ou degradação; harness só da área tocada; revisor não repete execução sem suspeita; Windows em lote, jogo e A/B só quando o caminho pode mudar | decisão do usuário (2026-11-08) | um erro que só um teste dispensado teria pego | `AGENTS.md` 2 |
| Desenho de contrato em rodada única: revisor rotula [B]/[D]; planejador fecha no doc; volta ao revisor só o delta (contestação de [B] ou mecanismo/dono/contrato/escopo novo); prompt aponta para o commit do fechamento sem repetir o doc; sem recomendação de modelo/esforço | decisão do usuário (2026-11-08); histórico: a revisão de desenho já era de uma rodada (10.5.13, 11.5.11, 5.14, 7.7.5); as passagens a mais vieram da revisão do pedido (T4.2), da conferência separada, da classe errada (7.7.1) e das rodadas de diff (L4 R1–R3) | um erro de desenho que só apareça no diff e custe mais que a rodada economizada, de forma repetida | `AGENTS.md` 2 e 10 |

## 5.1 Fatos medidos que orientam o trabalho

- **FE é limitado pela thread de trás, não pela GPU:**
  - 5700X com RTX: 10,85 µs por draw e 20,5 FPS;
  - 5800X3D com RX 9070 XT: 10,36 µs e 21,5 FPS. A GPU muito mais forte rendeu os mesmos 5% da CPU;
  - nos dois, a trás fica ~83% ocupada, então ~17% do tempo é espera;
  - o quadro custa `draws por quadro × tempo por draw ÷ busy`.
- O CSV de quadros bate com a contagem de `queued for display` do log, com diferença de até 0,01 FPS.
- O `semtitulo` no CSV vem de carregar o jogo pelo arquivo `main`, que não tem NACP (`Failed to read title for ROM!`,
  `core.cpp:366`). O ID aparece em `Loading ... program (<id>)`.

## 6. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| Dono do `Composite` (marco vencido; o `main` avança junto com o S1 validado): ações de syncpoint executam `Composite`/`TickFrame` fora da thread da GPU (vídeo/VIC); pool e scheduler sem trava | passo 1 entregue, validado no Windows (7.8.3) e aprovado (7.8.4, deixas D1–D4; D3: `RecordOwner` também roda por draw, custo entra na próxima medição conjunta); fica como hipótese com aviso sempre ligado; conserto vira contrato se houver divergência | `gpu-contract-inventory.md` 7.8 |
| S1: `RED` com tipo ≠ U32 (dispatch de compute do FE pulado) | entregue (`4eb543a`, S1.1); B1 do revisor (S1.3, S32 INC/DEC) corrigido pelo planejador em `29f34a6` (S1.4); Windows validado (S1.5); revisão do delta aprovada (`dc97953`); **marco: `main` avançado com 7.8 e S1** (`tests.exe [red-type]`, FE na cena dos ~70 s) | `native-shader-gaps.md` S1 |
| T1: **fechado** (T1.9: suíte completa 772/769 + 3 `[!shouldfail]`, 0 falhas); marco vencido, `main` avançado | — | `test-suite-health.md` T1.9 |
| G4 `[udp-local]`: servidor falso em loopback (`bbe242c`), sem confirmação no Windows | **baixa** (decisão do usuário: fora do trabalho de GPU) | `test-suite-health.md` T1.7–T1.8 |
| `tools/svc_generator.py` fora de sincronia com `svc.cpp`/`svc.h` (~2.500 linhas de diferença; imprime listas cruas no `.h`): regenerar apagaria edições manuais | baixa; registrar ao mexer em SVC | `ocarina-plan.md` O1.2 |
| Riscos sem defeito observado: `UpdatePagesCachedBatch` funde faixas sobrepostas; `registered_processes` vazio sem guarda | baixa | `test-suite-health.md` T1.1 |
| S2: `INC`/`DEC` inteiros de `RED`/`ATOM` viram leitura no recompilador Maxwell (silencioso) | baixa; o backend SPIR-V já tem `GlobalAtomicInc/Dec32` com laço CAS: candidato e conferências em S2.1, pronto para virar pedido localizado | `native-shader-gaps.md` S2.1 |
| Leituras de memória de dispositivo não mapeada (`device_memory_manager.inc:514`, faixas de 17 páginas parcialmente mapeadas) durante o jogo, FE e Bananza, nos dois braços do 7.7 | investigar depois; preexistente | zips `...232922`, `...235302` |
| Bananza: depois do vídeo, o jogo devolve a imagem ociosa ~41 mil vezes/s até sair (`native_video_decoder.cpp:728-741`, 1,36 milhão em 33 s), cada uma chama `PumpOutput`: CPU gasta numa thread de serviço, custo não medido | investigar depois (desempenho) | zip `...235302` |
| Bananza: avisos `Native channel suspended/resumed` | **feito** em `87a0289` (16 primeiros e 1 a cada 4096, com total); só compila no Windows | zip `...235302` |
| 7.5: contador de oclusão zerado a cada submissão | **adiado** (7.5.4): a investigação 7.5.3 pede um mecanismo novo grande; antes, um diagnóstico localizado conta zeramentos com query aberta e reports de amostras nos três jogos. Com 0, prioridade baixa; com > 0, 7.5.3 vai ao revisor como delta | `gpu-contract-inventory.md` 7.5.3–7.5.4 |
| A: download antigo sobre escrita pendente (Lichii `f06e901a`, Eglantine `fe2cd8be2`) | contrato | `t4-coherence-fix-plan.md` 2 |
| H1-b: clientes de `ObtainCPUBuffer` escrevem pela GPU sem marca | proposta de item T4.3b | `t4-coherence-fix-plan.md` 11.5.5 |
| Resíduo do T4.3: escritas de storage de submissões anteriores protegidas só pela marca e pelo `IsFree` | hipótese declarada | `t4-coherence-fix-plan.md` 11.5.1 |
| `Composite` fora da thread que grava (`native_video_decoder.cpp:129`, `cdma_pusher.cpp:111`): `Flush` sem trava e `TickFrame` intercalando com a gravação. O Eglantine `23457ccf7` consertou um crash da mesma família | hipótese, a verificar por leitura; precondição de qualquer mudança no dono do scheduler | `t4-coherence-fix-plan.md` 10.5.12, `future-optimizations-plan.md` 9 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl` (o `Composite` registrado em `gpu.cpp:435` descarta o handle); a GPU é destruída antes do `Host1x` (`core.cpp:462-463`). Leitura de 2026-11-08: serviços e núcleos param antes (`core.cpp:452-456`), então a janela parece fechada; conserto natural seria o `~Impl` desregistrar as ações | latente, hipótese | `frame-stats-design.md` 8.4 |
| O log descarta em silêncio o que chega antes de `Log::Initialize` (`logging.cpp:427`) | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B: trocas de transformação contadas (`guard`), não medidas em tempo | medição | `history/planner-2026-11.md` 4.1 |
| G residual: escritas menores que 4 B ou desalinhadas | declarado | `t4-coherence-fix-plan.md` 4.1 |
| Auditoria código/plano para Ocarina e desempenho (A1–A7) e estudo Lichii | critérios locais antes dos itens; sem port | `implementation-plan-audit.md`, `ocarina-lichii-adaptation-study.md` |
| Renome: validar instalação nova e modo portátil no Windows, sem migração (C1 não bloqueia) | validação do usuário | `history/reviewer-2026-11.md` 1 |
| `EDEN_CPU_WRITE_PAGES` ainda no código, rejeitado | remoção mecânica | `l4-policy-design.md` |
| Pasta de save `0000000000000000` modificada em 07/11 00:41 | hipótese, olhar se repetir | — |
| Carregamento longo do Pokopia (~66 s até a cena) | não investigado, a pedido do usuário | `history/planner-2026-11.md` 4.1 |
| `gpu_accuracy: High` no Bananza: split desligado, travadas de até 1,3 s, triângulos pretos | observação | idem |

## 7. Retirado (recente; o resto em `history/planner-2026-11.md` 8)

| Conclusão | Por que caiu |
| --- | --- |
| "O grão de 4 B custa −6,9% no FE" | não se repetiu em rodadas alternadas (−0,3%) |
| "O 4 B piora p99 e 1% low no Bananza" | rodadas curtas; nas longas, iguais |
| "O `semtitulo` vem da ordem de encerramento" | vem de carregar pelo `main`, sem NACP |
| "O `PerfStats` não é alimentado no FE" | o compositor chama `EndSystemFrame` (`nvdisp_disp0.cpp:104`) |
| "H1, H2a, H2b e H3 abertos, o T4.2 decide" (ainda listado no Aberto até 2026-11-07) | o T4.2 os confirmou no modelo e o T4.3 os consertou (M1/M2) |
| "A contaminação entre sessões do diagnóstico é impossível por construção" | `gpu.cpp:192-195` chamava `State()` três vezes; resolvido pelo vínculo de sessão |

## 8. Armadilhas

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores (`E:\GitRepos\vibeden-tools`), para sobreviver a um checkout.
- Perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1` do usuário.
- O clone da sessão pode vir raso: `git fetch --unshallow origin dev` antes de procurar um SHA dos docs.
- `vibeden.ps1 tests` usa `TestBuildDir`/`TestFilter` do config; um `vibeden.local.psd1` antigo não os tem e cai nos
  padrões (`build-tests`, todos os testes): acrescentar `TestFilter`.
- A primeira partida de uma build nova, ou num PC novo, compila shaders: compare a segunda.

## 9. Como verificar

`AGENTS.md` 6. Esperado hoje: list-diag 135 casos (132 + 3 `[!shouldfail]`) em cada um dos 10 `run`; uploads 87 casos,
nenhum `[!shouldfail]`; L4 38 casos por execução pura, 15 processos isolados, 35 mutações.
