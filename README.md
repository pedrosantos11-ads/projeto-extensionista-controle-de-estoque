# Projeto Extensionista: Controle de Estoque

Sistema de controle de estoque e vendas desenvolvido em C++17 com a biblioteca
[FTXUI](https://github.com/ArthurSonzogni/FTXUI).

O sistema possui interface de terminal, persistência dos dados em SQLite e
módulos separados para facilitar a manutenção e a evolução do projeto.

## Funcionalidades

- Cadastro de itens no estoque.
- Listagem e visualização detalhada dos itens.
- Edição e remoção de itens.
- Identificação de itens em nível crítico ou baixo.
- Registro de vendas.
- Histórico, edição e remoção de vendas.
- Ranking de itens mais vendidos.
- Tabela de clientes por quantidade comprada.
- Renomeação de clientes.
- Painel com resumo do estoque e das vendas.
- Persistência local em banco SQLite.
- Backup e restauração no Google Drive.

## Estrutura do projeto

```text
.
├── codigo/
│   ├── comum.hpp
│   ├── google_drive.cpp
│   ├── google_drive.hpp
│   ├── repositorio.hpp
│   ├── sistema_estoque.hpp
│   ├── telas_estoque.cpp
│   ├── telas_estoque.hpp
│   ├── telas_vendas.cpp
│   ├── telas_vendas.hpp
│   ├── ui.cpp
│   ├── ui.hpp
│   ├── util.cpp
│   ├── util.hpp
│   └── main.cpp
├── estoque.txt                 # dados antigos, preservados após a migração
├── vendas_semana.txt           # dados antigos, preservados após a migração
├── CMakeLists.txt
└── README.md
```

### `comum.hpp`

Centraliza os tipos compartilhados pelo sistema, como `ItemEstoque`, `Venda`,
`ClienteRanking` e `ItemRanking`, além do limite de estoque baixo e do caminho
do banco local.

Cada `ItemEstoque` possui ID, nome, categoria, quantidade e observação.

### `util.cpp` e `util.hpp`

Contêm funções auxiliares utilizadas por vários módulos:

- remoção de espaços desnecessários;
- tratamento do separador dos arquivos;
- divisão de linhas em campos;
- validação de números inteiros.

### `repositorio.hpp`

Implementa a persistência do estoque e das vendas no banco SQLite.

### `sistema_estoque.hpp`

Contém as regras de negócio e o estado do sistema. É responsável por adicionar,
editar e remover itens, registrar e editar vendas, gerar rankings e calcular os
resumos exibidos no painel.

### `ui.cpp` e `ui.hpp`

Concentram os componentes reutilizáveis da interface FTXUI, como títulos,
cartões de resumo, mensagens, confirmações e formulários.

### `telas_estoque.cpp` e `telas_estoque.hpp`

Implementam as telas e os menus relacionados ao estoque:

- cadastro;
- listagem;
- edição;
- remoção;
- itens críticos;
- menu de estoque.

### `telas_vendas.cpp` e `telas_vendas.hpp`

Implementam as telas e os menus relacionados às vendas:

- registro;
- histórico;
- edição e remoção;
- ranking de vendas;
- tabela de clientes;
- edição de clientes;
- menu de vendas.

### `main.cpp`

Inicializa o sistema, carrega os dados, exibe o menu principal e controla o
fluxo geral da aplicação.

## Como o projeto foi construído

O código original possuía todas as funções em um único arquivo. A
modularização separou as responsabilidades sem alterar os nomes das funções,
variáveis ou o comportamento do sistema:

1. Os tipos e configurações foram centralizados em `comum.hpp`.
2. As funções auxiliares foram movidas para `util.cpp`.
3. A persistência SQLite ficou em `repositorio.hpp`.
4. As regras de negócio ficaram em `sistema_estoque.hpp`.
5. Os componentes reutilizáveis da interface ficaram em `ui.cpp`.
6. As telas foram divididas entre estoque e vendas.
7. O backup OAuth ficou em `google_drive.cpp`.
8. O fluxo principal permaneceu em `main.cpp`.

## Requisitos

- CMake 3.16 ou superior;
- compilador compatível com C++17;
- Git;
- OpenSSL (componente Crypto);
- conexão com a internet na primeira configuração, para baixar FTXUI e SQLite.

## Compilação e execução

Na raiz do projeto, execute:

```bash
cmake -S . -B build
cmake --build build
./build/sistema
```

O `CMakeLists.txt` usa `FetchContent` para baixar automaticamente o FTXUI
versão `v7.0.3` durante a configuração, caso a opção padrão seja mantida.
Depois do primeiro download, a dependência fica armazenada em `build/_deps`.

Para usar uma instalação local do FTXUI em vez de baixar a dependência:

```bash
cmake -S . -B build \
  -DFTXUI_USE_SYSTEM_PACKAGE=ON \
  -DCMAKE_PREFIX_PATH="/caminho/para/ftxui"
cmake --build build
./build/sistema
```

## Banco de dados

Os dados são salvos em `estoque.db`, na mesma pasta em que o programa é executado.
Na primeira inicialização, se ainda não houver tabelas do sistema no banco,
os arquivos antigos `estoque.txt` e `vendas_semana.txt` são importados uma vez.
Os arquivos originais são preservados. Se uma venda antiga não puder ser
associada a um item existente, a migração falha sem apagar os arquivos, para
que os dados possam ser corrigidos antes de tentar novamente.

O banco contém duas tabelas principais:

- `itens`: ID, nome, categoria, quantidade e observação;
- `vendas`: ID da venda, ID e nome do produto, quantidade e cliente.

Todas as alterações são realizadas em transações SQLite.

## Backup no Google Drive

O menu principal permite conectar uma conta Google, enviar e restaurar o
arquivo `estoque.db`. Na primeira conexão, o sistema abre o navegador para o
usuário autorizar o acesso ao escopo `drive.file`. A autorização é armazenada no
cofre de credenciais do sistema operacional (Secret Service no Linux ou
Gerenciador de Credenciais do Windows).

O projeto precisa ser compilado com o Client ID e o Client Secret OAuth do tipo
**Aplicativo para computador**, criados pelo desenvolvedor no Google Cloud
Console. Eles identificam o cliente do aplicativo; cada usuário autoriza a
própria conta, sem compartilhar senhas ou tokens. Aplicativos desktop são
clientes públicos: o Client Secret incluído no executável não pode ser tratado
como segredo confidencial. O fluxo também usa PKCE.

No Linux, instale `secret-tool` e disponibilize um serviço de cofre de
credenciais compatível com Secret Service. No Windows, o sistema usa o
Gerenciador de Credenciais. O `curl` deve estar instalado e acessível pelo
`PATH` nos dois sistemas.

Para configurar as credenciais ao compilar:

```bash
cmake -S . -B build \
  -DGOOGLE_DRIVE_CLIENT_ID="seu-client-id" \
  -DGOOGLE_DRIVE_CLIENT_SECRET="seu-client-secret"
cmake --build build
```

O envio cria ou atualiza um arquivo chamado `estoque.db` no Drive da conta
autorizada. A restauração exige confirmação porque substitui o banco local.

Uma venda só é registrada quando a quantidade solicitada está disponível no
estoque. Ao editar uma venda, a quantidade anterior retorna ao estoque antes
da aplicação da nova quantidade; ao remover uma venda, suas unidades também
são devolvidas.

Por isso, execute o programa a partir da raiz do projeto para que os arquivos
sejam encontrados corretamente.

## Licença

Consulte o arquivo `LICENSE` para as condições de uso deste projeto.
