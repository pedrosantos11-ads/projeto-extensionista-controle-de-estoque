#pragma once

#include <ftxui/ftxui.hpp>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace ftxui;
using namespace std;

namespace config {
constexpr int LIMITE_ESTOQUE_BAIXO = 10;
const string ARQ_SQLITE = "estoque.db";
}

struct ItemEstoque {
    int id = 0;
    string nome;
    string categoria;
    int quantidade = 0;
    string observacao;
};

struct Venda {
    int produtoId = 0;
    string item;
    int quantidade = 0;
    string cliente;
};

struct ClienteRanking {
    string nome;
    long long totalComprado = 0;
};

struct ItemRanking {
    int produtoId = 0;
    string nome;
    long long totalVendido = 0;
};

struct ResultadoFormulario {
    bool confirmado = false;
    vector<string> valores;
};
