# Registro de `perf-ledger.md`

Seções movidas de `docs/perf-ledger.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/perf-ledger.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### 9.3 Parecer dos desenhos CQ3/CQ4/CQ5 sobre `e40bd75a` (revisor, 2026-11-13)

**Veredito:** CQ4 e CQ5 aprovados; CQ3 bloqueado por **Perf-B2**. Peça: 9.2. As peças são independentes;
o CQ4 não espera o delta de CQ3. Sem regressão medida que bloqueie os dois aprovados.

- **[B] Perf-B2 (CQ3): o teste proposto passa sem a otimização.** Evidência por leitura:
  `vk_graphics_pipeline.cpp`, lambda `buffer_handles`: no código atual, trocar o registro muda
  `cached->bytes == buffer_texture_bytes` para falso, decodifica de novo e já devolve o handle novo. Logo, guardar e
  comparar de novo (a mutação proposta em 9.2) mantém o resultado do único teste proposto. Viola `AGENTS.md` 5.3.
  **Fecha quando:** o desenho exige observação do trabalho eliminado para uma tabela de um elemento (por exemplo,
  contagem de cópias/comparações/guardas no caminho real extraído ou adaptado), além da correção do handle entre draws;
  a mutação que restaura esse trabalho derruba a asserção. Preservar também o caminho de tabelas maiores. Não basta
  afirmar ganho com `decoded`/`reused`: esses contadores medem decodificação, não as cópias/comparações evitadas.
- **[D] Perf-D4 (CQ4): a interface usada inclui `ForEachInRange`.** Os consumidores de `gpu_modified_ranges` em
  `DMACopy`, downloads e `ObtainBuffer` também a chamam; não são só os quatro métodos enumerados em 9.2.
  Alternativa: encaminhar as consultas/iterações da interface existente ao conjunto exato, mantendo o filtro encapsulado;
  testar a iteração após subtração/divisão e o espelhamento da cópia, além do diferencial de `Intersects`. A decisão de
  embrulhar o conjunto evita deixar os onze escritores para trás e cabe no contrato atual.
- **[D] Perf-D5 (CQ4): custo de `Subtract` depende da extensão, não dos intervalos presentes.** Sobre os 34 bits do
  dispositivo, pode fazer até 4.194.304 consultas à árvore para uma faixa do espaço inteiro, mesmo quase vazio.
  Alternativa: medir casos esparsos com faixas grandes, além do perfil do jogo, e considerar recalcular por palavras ou
  só páginas ligadas; o requisito é a mesma invariante, sem prescrever a implementação. O mapa denso ocupa 512 KiB,
  dentro do teto. CQ1 compartilha o mapa/invariante, preservando sua publicação e palavras atômicas próprias.
- **[D] Perf-D6 (CQ3): decodificação direta conserva sincronização e validação.** A cópia atual ocorre depois de obter a
  faixa e fazer download; eliminá-la não autoriza ler memória ainda suja na GPU nem pular `DecodeTableElements` (limites,
  exclusões e views nulas). Alternativa: separar o custo de guardar/comparar do custo da leitura coerente do registro.
- **CQ5:** conferidos `FrontWrite`, `FrontHandledOutsideDrawManager` e a classificação de instância. A guarda
  `method >= Regs::NUM_REGS` vem antes do acesso; a tabela substitui a classificação, mantendo shadow/replay e o
  tratamento executável. O teste exaustivo contra os switches congelados cobre a classificação proposta. Ganho continua
  estimativa até o perfil sem estatísticas, não promessa de duas chamadas eliminadas em todo método.
- **Fora do diff:** nada.

**Rodou:** só leitura dos desenhos e dos consumidores reais (`buffer_cache.h`, `range_sets.h/.inc`,
`vk_graphics_pipeline.cpp`, `maxwell_3d.cpp`). **Não rodou:** harness, mutação, build ou jogo: são desenhos sem código;
Perf-B2 foi demonstrado pelo fluxo já existente, sem repetir suíte. Próximos ids: Perf-B3/D7.

