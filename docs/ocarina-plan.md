# Plano do Ocarina (rodar e depois jogar)

Decisão do usuário (2026-11-08): o Ocarina, junto com o FE, é o jogo que ele quer jogar; meta mínima agora é **rodar**.
Fontes: `ocarina-lichii-adaptation-study.md` (K1, K2, G1–G3) e `implementation-plan-audit.md` A1. Regras de sempre:
nada ligado pelo ID do jogo; cada item é contrato próprio, desenhado aqui, com teste; o Lichii é referência de leitura.

## Ordem

| # | Item | Por que | Classe | Estado |
| --- | --- | --- | --- | --- |
| O0 | **Rodada de evidência** no build atual | saber onde para hoje | — (usuário) | **feito** (O0.1): para no boot com o resultado `0xF001` = `ResultInvalidEnumValue`, o mesmo que o tipo 3 da arbitragem devolve |
| O1 | **K1: `WaitIfEqual64`** e faixa de endereço sem volta | bloqueio de boot (O0.1) | contrato (kernel) | rascunho abaixo, para o revisor; **prioridade do codador** assim que fechar |
| O2 | K2: macros acima da instrução 0x1000 (RAM bruta e decodificada coerentes, JIT e interpretador) | uploads de macro perdidos | contrato (MME) | depois do O0 confirmar |
| O3 | 7.5: contador de amostras atravessando submissões | flashes brancos de um quadro relatados no Ocarina | contrato | escolhas em `gpu-contract-inventory.md` 7.5.5, para o revisor |
| O4 | Renderização: task/mesh (G1), warp 32 (G2), clears/queries/publicação (G3) | o que o O0 mostrar como primeira divergência | contrato | depois do O0 |

## O1. Rascunho do desenho do K1 (planejador, 2026-11-08, árvore `8e0d246`; contrato, rodada única)

**Fatos (verificado):**
- O tipo 3 não existe: `ArbitrationType` só tem 0–2 (`core/hle/kernel/svc_types.h:74-78`); o validador o rejeita com
  `ResultInvalidEnumValue` (`svc/svc_address_arbiter.cpp:30-39`).
- O valor é truncado no wrapper de 64 bits: `SvcWrap_WaitForAddress64` converte X2 para `int32_t` (`svc.cpp:1640-1645`);
  `WaitForAddress` (`svc_address_arbiter.cpp:44`), `KProcess::WaitAddressArbiter` (`k_process.h:494`) e
  `KAddressArbiter::WaitForAddress/WaitIfEqual` (`k_address_arbiter.h:44-62`) são `s32`.
- A leitura e a comparação são de 32 bits (`k_address_arbiter.cpp:306-331`) e o alinhamento exigido é de 4 bytes
  (`svc_address_arbiter.cpp:51`).
- `Memory::IsValidVirtualAddressRange` calcula `base + size` sem verificar volta (`core/memory.cpp:919-929`).

**Mecanismo proposto:**
1. `ArbitrationType::WaitIfEqual64 = 3`; aceito pelo validador **só** no ABI de 64 bits. No ABI de 32 bits o valor
   continua `s32` e o tipo 3 é rejeitado com `ResultInvalidEnumValue` (hipótese de ABI a confirmar pelo codador numa
   fonte verificável de SVC do Horizon, por exemplo os cabeçalhos do Atmosphère/libnx; se o 32 bits aceitar, o
   desenho volta como delta).
2. O valor passa a `s64` na cadeia do ABI de 64 bits: wrapper (X2 inteiro), `WaitForAddress`,
   `KProcess::WaitAddressArbiter`, `KAddressArbiter::WaitForAddress`. Tipos 0–2 continuam comparando os 32 bits baixos
   como hoje (sem mudar a semântica deles).
3. `WaitIfEqual64`: alinhamento de 8 bytes (`ResultInvalidAddress` se não), leitura de 64 bits do usuário validada
   (`ResultInvalidCurrentMemory` em falha), comparação de 64 bits e enfileiramento sob a mesma trava do scheduler que
   o `WaitIfEqual` usa; timeout, cancelamento por término e sinalização idênticos ao tipo 2. `SignalToAddress` não muda.
4. `IsValidVirtualAddressRange` recusa faixa que dá a volta (`size != 0 && base + size < base`) antes do laço.

**Testes (o codador escolhe onde, preferindo um arquivo puro na nuvem; o que só roda no `tests.exe` é declarado):**
mesmos 32 bits baixos com altos diferentes (não acorda/compara errado); bits altos não nulos iguais (espera);
desalinhado a 4 mas não a 8; faixa inválida e que cruza página; timeout zero, positivo e infinito; acordar por sinal e
por término; regressão dos tipos 0, 1 e 2; tipo 3 no ABI de 32 bits rejeitado; faixa com volta recusada. Mutações:
comparar só 32 bits; alinhamento de 4 no tipo 3; truncar no wrapper; sem verificação de volta.

**Validação no Windows:** build, `tests.exe`, e o Ocarina: o boot avança além do ponto do O0 (log), sem regressão de
FE/Bananza no boot (uma abertura de cada, sem A/B: não toca caminho quente).

**O que derrubaria:** o O0 mostrar que o Ocarina não chega ao tipo 3 (o bloqueio é outro); uma fonte de ABI que
contradiga o item 1.

## O0.1 Rodada de evidência (usuário roda, planejador analisa; 2026-11-08)

Build `fe77932` (log `eden_log.txt` avulso, sem zip; perfil sem estatística). O Ocarina (`0400486024DEC000`, firmware
sintetizado 23.0.0) carrega, abre os canais da GPU, inicia o split e, aos **8,35 s**, chama
`SetTerminateResult(0xf001)` (`application_functions.cpp:211`) e entra em `Userspace PANIC` (`svc_exception.cpp:56`);
a tela fica em "launching" até o usuário fechar aos 50 s. Nenhum quadro, nenhuma rejeição de shader ou QMD: o jogo
aborta antes de desenhar.

**Leitura (verificado o código, hipótese a causa):** `0xF001` é `ResultInvalidEnumValue` do kernel
(`svc_results.h:33`, módulo 1, descrição 120), exatamente o que `WaitForAddress` devolve para o tipo 3
(`svc_address_arbiter.cpp:30-39,52`). Outras SVCs também podem devolver esse resultado (`svc_info`, `svc_process`,
`svc_activity`, `svc_code_memory`, `svc_device_address_space`, `svc_resource_limit`), e o log não registra a SVC (o
`LOG_TRACE` de `WaitForAddress` está abaixo do nível). Junto com o relato externo, o K1 é a causa mais provável.
**O que derrubaria:** com o K1 implementado, o mesmo `0xf001` no mesmo ponto. Para separar antes, uma rodada com
`Kernel_SVC:Trace` no `log_filter` mostraria a última SVC que falhou (opcional; o K1 é pequeno e vale de qualquer jeito).
