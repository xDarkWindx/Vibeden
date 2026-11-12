# Pedidos em aberto ao codador

Escrito pelo planejador em 2026-11-12. B2b (S15.24) está com o revisor. Três itens, nesta ordem.
Papel: codador. Traga o commit do `dev` que traz este arquivo.

```text
Item: S15 B3, commits 2 e 3 (política `texture_handle_float_arm` e a heurística), com a lista fechada estendida.
Classe: contrato, com mitigação declarada atrás de política.
Especificação: `docs/native-shader-gaps.md` S15.21, com a decisão de S15.25 (a lista ganha `BindlessImageSampleDrefImplicitLod`; testes T1d e o braço de amostra sem comparação em T2).
Não fazer: aceitar outras amostras ou outros produtores; consertar a prova de alcance; nada além de S15.21 e S15.25.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de S15.21.
Resposta: modelo 4.2, como seção nova S15.26 em `docs/native-shader-gaps.md`.
```

```text
Item: delta de Walk-B7 (lote de queries contado antes de terminar) e Walk-B8 (métrica de textura renomeada como tamanho no jogo, teto) do D5.
Classe: localizada (diagnóstico). Um commit por bloqueante.
Especificação: `docs/ocarina-walk-design.md` 34, com o parecer 33.
Não fazer: mudar a ordem funcional da publicação de queries; mudar a conta dos bytes de textura; pular espera.
Pare: no fim da entrega.
Resposta: modelo 4.2, como seção nova 35 em `docs/ocarina-walk-design.md`.
```

```text
Item: alvos de `BRX` da captura deslocados de `cabeçalho / 16` (`program_capture.h`, `ResolveCaptureIndirectBranches`).
Classe: localizada: um cálculo de alvo errado, com o certo já no runtime (`NativeProgramAddress`); defeito confirmado em S15.23.
Especificação: `docs/native-shader-gaps.md` S15.25, parágrafo "Alvos de `BRX` da captura", com a evidência de S15.23. Os alvos passam a ser os que o CFG em execução usa; teste que falha sem a correção; a entrega lista o que consome esses alvos e o que muda em cada consumidor (extensão da captura além do primeiro `EXIT`, frontend direto, `.txt` do dump).
Não fazer: mexer no runtime, que está certo; mudar o formato do `.txt`.
Pare: no fim da entrega; ou antes, se a correção mudar o código capturado (tamanho ou hash) de algum programa do dump: aí é mudança de identidade de cache, e volta ao planejador.
Resposta: modelo 4.2, como seção nova S15.27 em `docs/native-shader-gaps.md`.
```

**Aviso (2026-11-12), vale para todos os itens acima:** os dumps de shader viraram **um zip só**,
`docs/dumps/shaders.zip` (`docs/dumps/README.md`). `docs/dumps/2026-11-10-ocarina-cena3d/dump_ocarina.zip` e
`tools/native-lowering-diff/corpus/dump_jogos_11-11.zip` não existem mais. Para o corpus de cada um:
`python3 -I tools/dumps/shader_zip.py extract <pasta> --origin 2026-11-10-ocarina-cena3d` (a sonda de handles já faz
isso por padrão) e, para "o zip de S14", as chegadas `2026-11-10-ocarina-cena3d` e `2026-11-11-jogos`. As contagens
dos relatos continuam reproduzíveis por chegada. Há uma chegada nova, `2026-11-12-ocarina-d89f3c5` (só `.bin` e `.txt`).

