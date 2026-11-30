#include "sistema_estoque.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace std;

void exigir(bool condicao, const char* expressao, int linha) {
    if (!condicao) {
        cerr << "Falha na linha " << linha << ": " << expressao << '\n';
        exit(EXIT_FAILURE);
    }
}

#define EXIGIR(expressao) exigir((expressao), #expressao, __LINE__)

void executarSql(const string& sql) {
    sqlite3* banco = nullptr;
    EXIGIR(sqlite3_open("estoque.db", &banco) == SQLITE_OK);
    const int resultado =
        sqlite3_exec(banco, sql.c_str(), nullptr, nullptr, nullptr);
    sqlite3_close(banco);
    EXIGIR(resultado == SQLITE_OK);
}

int main() {
    const filesystem::path diretorio =
        filesystem::temp_directory_path() /
        ("controle_estoque_repositorio_test_" +
         to_string(chrono::steady_clock::now().time_since_epoch().count()));
    filesystem::create_directories(diretorio);
    const filesystem::path anterior = filesystem::current_path();
    filesystem::current_path(diretorio);

    {
        ofstream estoqueAntigo("estoque.txt");
        estoqueAntigo << "Arroz|25|Pacote de 5 kg\n"
                      << "2|Feijão|Alimentos|8|\n";
        EXIGIR(estoqueAntigo.good());
    }
    {
        ofstream vendasAntigas("vendas_semana.txt");
        vendasAntigas << "2|Feijão|2|Maria\n"
                      << "Arroz|3|João\n";
        EXIGIR(vendasAntigas.good());
    }

    {
        Repositorio repositorio;
        vector<ItemEstoque> estoqueLido;
        vector<Venda> vendasLidas;
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(repositorio.carregarVendas(vendasLidas));
        EXIGIR(estoqueLido.size() == 2);
        EXIGIR(estoqueLido[0].id == 1);
        EXIGIR(estoqueLido[0].nome == "Arroz");
        EXIGIR(estoqueLido[1].id == 2);
        EXIGIR(estoqueLido[1].quantidade == 8);
        EXIGIR(vendasLidas.size() == 2);
        EXIGIR(vendasLidas[0].cliente == "Maria");
        EXIGIR(vendasLidas[0].produtoId == 2);
        EXIGIR(vendasLidas[1].produtoId == 1);
        EXIGIR(filesystem::exists("estoque.txt"));
        EXIGIR(filesystem::exists("vendas_semana.txt"));

        vector<ItemEstoque> estoque = estoqueLido;
        vector<Venda> vendas = vendasLidas;
        estoque[0].quantidade = 20;
        EXIGIR(repositorio.salvarEstoque(estoque));
        estoqueLido.clear();
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(estoqueLido[0].quantidade == 20);

        const string copia = "copia-segura.db";
        EXIGIR(repositorio.criarCopiaSegura(copia));
        EXIGIR(filesystem::exists(copia));

        vector<ItemEstoque> estoqueVazio;
        vector<Venda> vendasVazias;
        EXIGIR(repositorio.salvarTudo(estoqueVazio, vendasVazias));
        EXIGIR(repositorio.restaurarCopia(copia));
        estoqueLido.clear();
        vendasLidas.clear();
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(repositorio.carregarVendas(vendasLidas));
        EXIGIR(estoqueLido.size() == 2);
        EXIGIR(vendasLidas.size() == 2);

        sqlite3* bancoInvalido = nullptr;
        EXIGIR(sqlite3_open("esquema-invalido.db", &bancoInvalido) == SQLITE_OK);
        EXIGIR(sqlite3_exec(
                   bancoInvalido,
                   "CREATE TABLE itens(outro TEXT);"
                   "CREATE TABLE vendas(outro TEXT);",
                   nullptr, nullptr, nullptr) == SQLITE_OK);
        EXIGIR(sqlite3_close(bancoInvalido) == SQLITE_OK);
        EXIGIR(!repositorio.restaurarCopia("esquema-invalido.db"));
        estoqueLido.clear();
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(estoqueLido.size() == 2);

        sqlite3* dadosInvalidos = nullptr;
        EXIGIR(sqlite3_open("dados-invalidos.db", &dadosInvalidos) == SQLITE_OK);
        EXIGIR(sqlite3_exec(
                   dadosInvalidos,
                   "CREATE TABLE itens("
                   "id INTEGER, nome TEXT, categoria TEXT, quantidade INTEGER, "
                   "observacao TEXT);"
                   "CREATE TABLE vendas("
                   "produto_id INTEGER, produto_nome TEXT, quantidade INTEGER, "
                   "cliente TEXT);"
                   "INSERT INTO itens VALUES(1, 'Arroz', 'Alimentos', -1, '');",
                   nullptr, nullptr, nullptr) == SQLITE_OK);
        EXIGIR(sqlite3_close(dadosInvalidos) == SQLITE_OK);
        EXIGIR(!repositorio.restaurarCopia("dados-invalidos.db"));
        estoqueLido.clear();
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(estoqueLido.size() == 2);

        {
            ofstream arquivo("arquivo-invalido.db");
            arquivo << "isso nao e um banco sqlite";
            EXIGIR(arquivo.good());
        }
        EXIGIR(!repositorio.restaurarCopia("arquivo-invalido.db"));
        estoqueLido.clear();
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(estoqueLido.size() == 2);
    }

    {
        Repositorio repositorio;
        vector<ItemEstoque> estoqueLido;
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(estoqueLido.size() == 2);
        EXIGIR(estoqueLido[0].quantidade == 20);
    }

    const filesystem::path diretorioMigracaoFalha =
        diretorio / "migracao-invalida";
    filesystem::create_directories(diretorioMigracaoFalha);
    filesystem::current_path(diretorioMigracaoFalha);
    {
        ofstream estoqueAntigo("estoque.txt");
        estoqueAntigo << "1|Arroz|Alimentos|10|\n";
        EXIGIR(estoqueAntigo.good());
        ofstream vendasAntigas("vendas_semana.txt");
        vendasAntigas << "99|Produto inexistente|1|Maria\n";
        EXIGIR(vendasAntigas.good());
    }
    {
        Repositorio repositorio;
        vector<ItemEstoque> estoqueLido;
        EXIGIR(!repositorio.carregarEstoque(estoqueLido));
        EXIGIR(filesystem::exists("estoque.txt"));
        EXIGIR(filesystem::exists("vendas_semana.txt"));
    }
    {
        ofstream vendasAntigas("vendas_semana.txt");
        vendasAntigas << "1|Arroz|1|Maria\n";
        EXIGIR(vendasAntigas.good());
    }
    {
        Repositorio repositorio;
        vector<ItemEstoque> estoqueLido;
        vector<Venda> vendasLidas;
        EXIGIR(repositorio.carregarEstoque(estoqueLido));
        EXIGIR(repositorio.carregarVendas(vendasLidas));
        EXIGIR(estoqueLido.size() == 1);
        EXIGIR(vendasLidas.size() == 1);
    }

    const filesystem::path diretorioFalhas = diretorio / "falhas-persistencia";
    filesystem::create_directories(diretorioFalhas);
    filesystem::current_path(diretorioFalhas);
    {
        SistemaEstoque sistema;
        EXIGIR(sistema.carregarTudo());

        executarSql(
            "CREATE TRIGGER bloquear_item_insert BEFORE INSERT ON itens "
            "BEGIN SELECT RAISE(ABORT, 'teste'); END;");
        string erro;
        EXIGIR(!sistema.adicionarItem(1, "Arroz", "Alimentos", 10, "", erro));
        EXIGIR(sistema.getEstoque().empty());
        executarSql("DROP TRIGGER bloquear_item_insert;");

        EXIGIR(sistema.adicionarItem(1, "Arroz", "Alimentos", 10, "", erro));
        executarSql(
            "CREATE TRIGGER bloquear_item_update BEFORE UPDATE ON itens "
            "BEGIN SELECT RAISE(ABORT, 'teste'); END;");
        EXIGIR(!sistema.editarItem(0, "Cereais", 7, "alterado", erro));
        EXIGIR(sistema.getEstoque()[0].categoria == "Alimentos");
        EXIGIR(sistema.getEstoque()[0].quantidade == 10);
        executarSql("DROP TRIGGER bloquear_item_update;");

        executarSql(
            "CREATE TRIGGER bloquear_cliente BEFORE INSERT ON vendas "
            "WHEN NEW.cliente='Bloqueado' "
            "BEGIN SELECT RAISE(ABORT, 'teste'); END;");
        EXIGIR(!sistema.registrarVenda(0, 2, "Bloqueado", erro));
        EXIGIR(sistema.getEstoque()[0].quantidade == 10);
        EXIGIR(sistema.getVendas().empty());
        EXIGIR(sistema.registrarVenda(0, 2, "Maria", erro));
        EXIGIR(!sistema.editarVenda(0, 3, "Bloqueado", erro));
        EXIGIR(sistema.getEstoque()[0].quantidade == 8);
        EXIGIR(sistema.getVendas()[0].quantidade == 2);
        EXIGIR(!sistema.renomearCliente("Maria", "Bloqueado", erro));
        EXIGIR(sistema.getVendas()[0].cliente == "Maria");
        executarSql("DROP TRIGGER bloquear_cliente;");

        executarSql(
            "CREATE TRIGGER bloquear_recriacao BEFORE INSERT ON itens "
            "BEGIN SELECT RAISE(ABORT, 'teste'); END;");
        EXIGIR(!sistema.removerVenda(0, erro));
        EXIGIR(sistema.getEstoque()[0].quantidade == 8);
        EXIGIR(sistema.getVendas().size() == 1);
        executarSql("DROP TRIGGER bloquear_recriacao;");
    }
    {
        SistemaEstoque sistema;
        EXIGIR(sistema.carregarTudo());
        EXIGIR(sistema.getEstoque().size() == 1);
        EXIGIR(sistema.getEstoque()[0].quantidade == 8);
        EXIGIR(sistema.getVendas().size() == 1);
        EXIGIR(sistema.getVendas()[0].cliente == "Maria");
    }

    const filesystem::path diretorioRanking = diretorio / "ranking";
    filesystem::create_directories(diretorioRanking);
    filesystem::current_path(diretorioRanking);
    {
        SistemaEstoque sistema;
        EXIGIR(sistema.carregarTudo());
        string erro;
        EXIGIR(sistema.adicionarItem(1, "Produto", "Categoria A", 5, "", erro));
        EXIGIR(sistema.adicionarItem(2, "Produto", "Categoria B", 5, "", erro));
        EXIGIR(sistema.registrarVenda(0, 1, "Ana", erro));
        EXIGIR(sistema.registrarVenda(1, 1, "Bia", erro));
        const int quantidadeMaxima = numeric_limits<int>::max();
        EXIGIR(sistema.adicionarItem(3, "Grande A", "Categoria C",
                                     quantidadeMaxima, "", erro));
        EXIGIR(sistema.adicionarItem(4, "Grande B", "Categoria D",
                                     quantidadeMaxima, "", erro));
        EXIGIR(sistema.adicionarItem(5, "Grande vendido", "Categoria E",
                                     quantidadeMaxima, "", erro));
        EXIGIR(sistema.registrarVenda(4, quantidadeMaxima, "Ana", erro));
        EXIGIR(sistema.editarItem(4, "Categoria E", quantidadeMaxima, "", erro));
        EXIGIR(sistema.registrarVenda(4, quantidadeMaxima, "Ana", erro));
        EXIGIR(sistema.totalUnidades() ==
               2LL * quantidadeMaxima + 8);
        const auto ranking = sistema.rankingItens();
        EXIGIR(ranking.size() == 3);
        vector<int> ids;
        for (const auto& item : ranking) ids.push_back(item.produtoId);
        sort(ids.begin(), ids.end());
        EXIGIR(ids[0] == 1);
        EXIGIR(ids[1] == 2);
        const auto grandeVendido = find_if(
            ranking.begin(), ranking.end(),
            [](const ItemRanking& item) { return item.produtoId == 5; });
        EXIGIR(grandeVendido != ranking.end());
        EXIGIR(grandeVendido->totalVendido == 2LL * quantidadeMaxima);
    }

    filesystem::current_path(anterior);
    filesystem::remove_all(diretorio);
    cout << "repositorio_sqlite: OK\n";
    return 0;
}
