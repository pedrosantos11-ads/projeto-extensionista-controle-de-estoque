#include "repositorio.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace std;

int main() {
    const filesystem::path diretorio =
        filesystem::temp_directory_path() / "controle_estoque_repositorio_test";
    filesystem::remove_all(diretorio);
    filesystem::create_directories(diretorio);
    const filesystem::path anterior = filesystem::current_path();
    filesystem::current_path(diretorio);

    {
        Repositorio repositorio;
        vector<ItemEstoque> estoque = {
            {1, "Arroz", "Alimentos", 25, "Pacote de 5 kg"},
            {2, "Feijão", "Alimentos", 8, ""}
        };
        vector<Venda> vendas = {
            {1, "Arroz", 3, "Maria"}
        };

        assert(repositorio.salvarTudo(estoque, vendas));

        vector<ItemEstoque> estoqueLido;
        vector<Venda> vendasLidas;
        assert(repositorio.carregarEstoque(estoqueLido));
        assert(repositorio.carregarVendas(vendasLidas));
        assert(estoqueLido.size() == 2);
        assert(estoqueLido[0].nome == "Arroz");
        assert(estoqueLido[1].quantidade == 8);
        assert(vendasLidas.size() == 1);
        assert(vendasLidas[0].cliente == "Maria");
        assert(vendasLidas[0].produtoId == 1);

        estoque[0].quantidade = 20;
        assert(repositorio.salvarEstoque(estoque));
        estoqueLido.clear();
        assert(repositorio.carregarEstoque(estoqueLido));
        assert(estoqueLido[0].quantidade == 20);

        const string copia = "copia-segura.db";
        remove(copia.c_str());
        assert(repositorio.criarCopiaSegura(copia));
        assert(filesystem::exists(copia));

        vector<ItemEstoque> estoqueVazio;
        vector<Venda> vendasVazias;
        assert(repositorio.salvarTudo(estoqueVazio, vendasVazias));
        assert(repositorio.restaurarCopia(copia));
        estoqueLido.clear();
        vendasLidas.clear();
        assert(repositorio.carregarEstoque(estoqueLido));
        assert(repositorio.carregarVendas(vendasLidas));
        assert(estoqueLido.size() == 2);
        assert(vendasLidas.size() == 1);

        const string invalida = "arquivo-invalido.db";
        {
            ofstream arquivo(invalida);
            arquivo << "isso nao e um banco sqlite";
        }
        assert(!repositorio.restaurarCopia(invalida));
        estoqueLido.clear();
        assert(repositorio.carregarEstoque(estoqueLido));
        assert(estoqueLido.size() == 2);
    }

    filesystem::current_path(anterior);
    filesystem::remove_all(diretorio);
    cout << "repositorio_sqlite: OK\n";
    return 0;
}
