# Plano de melhorias do projeto

Este plano divide as melhorias entre A, B e C. O objetivo é corrigir primeiro os
problemas de execução, depois tornar os testes confiáveis e, por fim, medir o
desempenho com uma carga que permita comparar as políticas de fila.

Estado observado na `main` em 17/11/2026: `make -B test` compila sem avisos e os
três testes atuais passam. Isso ainda não cobre todos os casos de encerramento
nem valida as conclusões de desempenho do README.

## Responsabilidades e ordem

| Pessoa | Responsabilidade | Arquivos principais |
| --- | --- | --- |
| A | Execução, sinais, validação de entrada e recursos | `src/atendimento.c`, `src/keyboard.c`, `src/keyboard.h`, `src/app.h`, `src/reception.c` |
| B | Build e testes de integração | `Makefile`, `integration.sh`, `.gitattributes`, `tests/` |
| C | Benchmarks e documentação dos resultados | `bench.sh`, `polling_bench.sh`, `README.md` |

A e B podem começar em paralelo, pois seus arquivos não se sobrepõem. B deve
rodar os testes finais depois de integrar as mudanças de A. C pode preparar os
scripts em paralelo, mas só deve publicar números e conclusões após A e B
estarem integrados. Cada pessoa deve manter seus commits restritos aos arquivos
sob sua responsabilidade e avisar as demais antes de alterar um arquivo alheio.

## A — Corrigir o fluxo de execução

### A1. Encerramento por SIGINT e SIGTERM — prioridade alta

**Problema:** `tratar_sinal()` chama `teclado_restore()` e altera campos de
`app_t` dentro do handler. A restauração do terminal e outras operações de
limpeza devem ocorrer no fluxo normal do programa.

**Fazer:**

1. Deixar o handler apenas registrar a solicitação de saída em uma variável
   global `volatile sig_atomic_t`.
2. Fazer a thread de teclado ou outro ponto do laço cooperativo observar essa
   variável e sinalizar o encerramento em `app_t`. Garantir que o sinal também
   seja tratado se chegar antes da criação das threads ou durante
   `analyst_spawn()`.
3. Centralizar a limpeza em um caminho comum: terminar as threads, esvaziar a
   LNG, parar e recolher o analista, terminar e recolher clientes restantes,
   restaurar o terminal e remover os semáforos nomeados.
4. Verificar os retornos de `sigaction()` e das operações essenciais de
   inicialização. Uma falha deve produzir mensagem e código de saída não zero.

**Aceite:** Ctrl-C durante a execução encerra sem travar, restaura o terminal e
não deixa processos filhos nem os semáforos do projeto. O mesmo deve valer para
SIGTERM. B automatizará esses cenários em `integration.sh`.

### A2. Validar os limites de N e X — prioridade alta

**Problema:** `validar_argumentos()` aceita um `long` para `N` e o converte para
`int` sem verificar `INT_MAX`. Um número maior pode virar negativo. Valores
extremos de `X` também podem causar overflow no cálculo do prazo
`chegada_ms + paciencia_ms`.

**Fazer:** rejeitar `N > INT_MAX` antes da conversão e definir um limite seguro
para `X`, coerente com o tipo usado para o prazo. Manter a mensagem de uso e o
código de saída 1 para entradas inválidas.

**Aceite:** `./atendimento 2147483648 1`, entradas fora da faixa de `long`,
`X=0` e valores de `X` que fariam o prazo transbordar terminam rapidamente com
erro, sem criar filhos.

### A3. Fechar recursos e propagar falhas — prioridade média

**Problema:** o processo principal remove os nomes dos semáforos com
`sem_unlink()`, mas não fecha todos os descritores abertos com `sem_open()`.
Além disso, uma falha de `fork()` na Recepção apenas interrompe o laço, podendo
resultar em saída aparentemente bem-sucedida.

**Fazer:** chamar `sem_close()` para cada semáforo aberto pelo processo, depois
que as threads e o analista não precisarem mais dele; tratar a abertura parcial
sem perder o descritor que foi criado. Marcar falhas de `fork()`, `waitpid()` e
outras falhas irrecuperáveis em `app->fatal`, solicitar parada e devolver código
de saída não zero. Preservar a regra de recolher todos os filhos criados.

**Aceite:** falhas simuladas não ficam em loop infinito nem terminam com código
zero; execuções repetidas não deixam filhos ou semáforos do projeto. Rodar
Valgrind quando disponível e registrar o resultado.

### A4. Preservar o estado original do terminal — prioridade média

**Problema:** `teclado_restore()` sempre remove `O_NONBLOCK`, mesmo que ele já
estivesse ativo antes do programa.

**Fazer:** guardar os flags originais obtidos com `fcntl(F_GETFL)` e restaurar
exatamente esses flags, além dos atributos `termios`. Tratar separadamente
entrada interativa e `stdin` redirecionado.

**Aceite:** após execução normal, `s`, Ctrl-C ou falha de inicialização, os
atributos e flags do terminal/entrada são iguais aos anteriores.

## B — Tornar o build e os testes confiáveis

### B1. Corrigir finais de linha dos scripts — prioridade alta

**Problema:** nesta cópia Windows, `bench.sh`, `polling_bench.sh` e
`integration.sh` aparecem como `CRLF` no diretório de trabalho. O Bash na WSL
falha antes de executar `integration.sh`.

**Fazer:** criar `.gitattributes` com `*.sh text eol=lf` e normalizar os três
scripts. Conferir com `git ls-files --eol '*.sh'`: os scripts devem aparecer
como `w/lf`. Verificar em um checkout novo no Windows/WSL.

**Aceite:** `bash integration.sh`, `bash bench.sh 20 50 2` e
`bash polling_bench.sh` iniciam sem precisar de `sed`.

### B2. Corrigir os cenários de integração — prioridade alta

**Fazer:**

1. No caso `N=0`, iniciar `atendimento` imediatamente e enviar `s` após um
   segundo pelo pipe, por exemplo com `(sleep 1; printf 's\n') | ...`. Nesse
   cenário, não exigir `(0/0)`: clientes podem ser atendidos no primeiro segundo.
2. Em `N=1` e `N=120`, exigir denominadores exatamente 1 e 120. Contar os PIDs
   impressos e comparar com `attended`; validar `0 <= satisfied <= attended`.
3. Aplicar timeout também ao caso de Ctrl-C e verificar o resultado real do
   processo. O `|| true` atual esconde falhas. Conferir a restauração do
   terminal quando o teste estiver ligado a um TTY.
4. Procurar somente os semáforos do projeto (`sem.sem_atend` e
   `sem.sem_block`) e somente processos pertencentes à execução do teste.
   Verificações globais como `pgrep cliente|analista` podem acusar processos de
   outra pessoa ou outra execução.
5. Usar um diretório temporário próprio para saídas do teste e limpá-lo ao
   sair. Preservar mensagens de erro úteis se o build ou um caso falhar.

**Aceite:** cada caso falha quando sua contagem, saída, limpeza ou tempo limite
é violado. A suíte passa em WSL com `bash integration.sh` e não depende de
outros processos ou semáforos existentes na máquina.

### B3. Ajustar os alvos do Makefile — prioridade média

**Fazer:** manter `make test` para os testes em `tests/` e adicionar um alvo
explícito `make integration` para executar `integration.sh`. Corrigir
`make bench` para aceitar e repassar `N`, `X` e `R` ao `bench.sh` (ou remover o
alvo sem argumentos e documentar o comando direto). Combinar a interface do
alvo com C, que é responsável pelo script de benchmark.

**Aceite:** `make test`, `make integration` e a forma documentada de executar
`make bench` funcionam em um checkout limpo.

## C — Medir desempenho antes de otimizar

### C1. Refazer o benchmark de polling — prioridade alta

**Problema:** `polling_bench.sh` mede `sched_yield()` do sistema contra
`usleep()`, não o `thread_yield()` do projeto. Os dois trechos também usam
números diferentes de iterações. A conclusão de que dormir é “178× mais lento”
não descreve o custo real do escalonador cooperativo.

**Fazer:** criar cargas equivalentes com as mesmas iterações, mesmos clientes e
mesmo trabalho útil. Medir separadamente tempo total, tempo de CPU e latência
de resposta, repetindo cada cenário. Se comparar espera ativa com uma pausa,
explicitar que `usleep()` dentro de uma thread cooperativa bloqueia o processo
inteiro; uma eventual estratégia de espera deve respeitar essa restrição.

**Aceite:** o script informa claramente o que foi medido, as unidades e o
número de repetições. O README apresenta os dados novos e retira a conclusão
“178×” se ela não for sustentada por esse experimento.

### C2. Fortalecer a comparação EDF × FIFO — prioridade alta

**Problema:** cada `cliente` chama `srand(time(NULL))`. Clientes lançados no
mesmo segundo tendem a receber o mesmo tempo de serviço. O arquivo
`cliente.c` é fornecido pelo professor e não deve ser alterado; isso limita a
variedade da carga usada pelo benchmark atual.

**Fazer:** manter o benchmark ponta a ponta, mas registrar essa limitação.
Adicionar uma carga controlada para comparar as políticas com chegadas,
prioridades, prazos e serviços variados. Usar a mesma carga para EDF e FIFO,
repetir as medições, apresentar dispersão e conferir que o total de atendidos
seja `N` em toda execução. Revisar no README afirmações gerais como “EDF
minimiza o tempo total”: os dados só sustentam os cenários medidos.

**Aceite:** as tabelas deixam claros ambiente, parâmetros, repetições, média,
dispersão e contagem final. A conclusão diferencia resultados observados de
propriedades gerais do algoritmo.

### C3. Evitar efeitos colaterais do benchmark — prioridade média

**Problema:** `bench.sh` usa `make clean` antes de cada política e novamente no
final, deixando o projeto sem executáveis após a medição.

**Fazer:** construir variantes em diretórios separados ou restaurar o build
padrão ao final, inclusive quando ocorrer erro. Informar ao usuário se o
benchmark alterou os binários. Adicionar timeout às execuções para que uma
falha do programa não prenda o benchmark indefinidamente.

**Aceite:** depois de `bench.sh N X R`, o build padrão continua disponível;
falhas e timeouts são reportados com código não zero.

## Validação final conjunta

1. Em checkout limpo na WSL: `make -B test` e `make integration`.
2. Executar entradas inválidas, `N=0` com `s`, `N=120` e Ctrl-C; conferir saída,
   códigos de retorno, terminal, processos filhos e semáforos do projeto.
3. Rodar os dois benchmarks com os parâmetros registrados no README e repetir
   as medições em sistema de arquivos Linux (`~/...`), para reduzir o custo de
   acesso a arquivos em `/mnt/c` durante a comparação.
4. Confirmar `git status` limpo e ausência de mudanças em `src/cliente.c`.

Só depois desses passos comparar números de desempenho. A fila tem limite de
100 itens; sua busca linear não é uma prioridade de otimização sem um perfil
mostrando que ela é um gargalo.
