# Handoff: revisor

Atualizado em 2026-11-22. VM-0-D3 revisto em 7.10.41 e delta do SP-T em 32.130.

## 1. Agora

- VM-0-D3 bloqueado por VM-0-B1 e B2 (7.10.41). Corrigir a comparação com o coletor e garantir uma só
  geração por retrato antes da caminhada.
- SP-T bloqueado por SP-T-B1 (32.130). O parecer propõe liberar só a entrada que acrescenta ao sink e
  testar o draw adiado. Guarda de leitura, B2 e B3 fechados no desenho.
- 1A/1B parados por 32.117/32.119. Camada 2 aprovada como direção, com desenho próprio.
- Blocos Críticos 1 a 4 aprovados no diff. Evidência da rodada Windows em 32.115.

## 2. Aguardando validação

- SP Etapa 0 lida (32.119). A SP-T-M de 32.126 é triagem. O fim da própria lista pode ser o primeiro portão (32.130).
- A correção de listas de 32.115 segue na frente aplicável enquanto o desenho SP fecha.

## 3. Passagens em aberto

- Próximas revisões: SP-T-M (`1a1982ed`) e VM-0-D4 (`f34bf69d`), quando chegarem na caixa. SP-T-B1 em 32.130.
