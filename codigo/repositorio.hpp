#pragma once

#include "util.hpp"
#include <sqlite3.h>
#include <cstdio>
#include <filesystem>
#include <fstream>

class Repositorio {
public:
    Repositorio() {
        db = nullptr;
        abrir();
    }

    ~Repositorio() {
        fechar();
    }

    bool abrir() {
        fechar();
        if (sqlite3_open(config::ARQ_SQLITE.c_str(), &db) != SQLITE_OK) {
            fechar();
            return false;
        }
        sqlite3_busy_timeout(db, 5000);
        bool bancoNovo = false;
        if (!semTabelasDoSistema(bancoNovo)) {
            fechar();
            return false;
        }
        if (!criarSchema()) {
            fechar();
            return false;
        }
        if (bancoNovo && !migrarArquivosAntigos()) {
            sqlite3_exec(db, "DROP TABLE IF EXISTS vendas;"
                             "DROP TABLE IF EXISTS itens;",
                         nullptr, nullptr, nullptr);
            fechar();
            return false;
        }
        return true;
    }

    bool carregarEstoque(vector<ItemEstoque>& estoque) {
        estoque.clear();
        if (!db) return false;
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "SELECT id, nome, categoria, quantidade, observacao "
            "FROM itens ORDER BY id";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            estoque.push_back({
                sqlite3_column_int(stmt, 0),
                reinterpretacaoTexto(stmt, 1),
                reinterpretacaoTexto(stmt, 2),
                sqlite3_column_int(stmt, 3),
                reinterpretacaoTexto(stmt, 4)
            });
        }
        const int resultado = sqlite3_finalize(stmt);
        return resultado == SQLITE_OK;
    }

    bool salvarEstoque(const vector<ItemEstoque>& estoque) {
        if (!db) return false;
        if (!transacaoInicio()) return false;
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "INSERT INTO itens(id, nome, categoria, quantidade, observacao) "
            "VALUES (?, ?, ?, ?, ?) "
            "ON CONFLICT(id) DO UPDATE SET "
            "nome=excluded.nome, categoria=excluded.categoria, "
            "quantidade=excluded.quantidade, observacao=excluded.observacao";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            transacao(false);
            return false;
        }
        for (const auto& item : estoque) {
            sqlite3_reset(stmt);
            sqlite3_clear_bindings(stmt);
            sqlite3_bind_int(stmt, 1, item.id);
            sqlite3_bind_text(stmt, 2, item.nome.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, item.categoria.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 4, item.quantidade);
            sqlite3_bind_text(stmt, 5, item.observacao.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                transacao(false);
                return false;
            }
        }
        sqlite3_finalize(stmt);
        sqlite3_stmt* existentesStmt = nullptr;
        if (sqlite3_prepare_v2(db, "SELECT id FROM itens", -1, &existentesStmt, nullptr) != SQLITE_OK) {
            transacao(false);
            return false;
        }
        vector<int> idsAusentes;
        int passo = SQLITE_OK;
        while ((passo = sqlite3_step(existentesStmt)) == SQLITE_ROW) {
            const int id = sqlite3_column_int(existentesStmt, 0);
            if (none_of(estoque.begin(), estoque.end(), [id](const ItemEstoque& item) {
                    return item.id == id;
                })) {
                idsAusentes.push_back(id);
            }
        }
        const int finalizado = sqlite3_finalize(existentesStmt);
        if (passo != SQLITE_DONE || finalizado != SQLITE_OK) {
            transacao(false);
            return false;
        }
        sqlite3_stmt* removerStmt = nullptr;
        if (sqlite3_prepare_v2(db, "DELETE FROM itens WHERE id=?", -1, &removerStmt, nullptr) != SQLITE_OK) {
            transacao(false);
            return false;
        }
        for (const int id : idsAusentes) {
            sqlite3_reset(removerStmt);
            sqlite3_clear_bindings(removerStmt);
            sqlite3_bind_int(removerStmt, 1, id);
            if (sqlite3_step(removerStmt) != SQLITE_DONE) {
                sqlite3_finalize(removerStmt);
                transacao(false);
                return false;
            }
        }
        sqlite3_finalize(removerStmt);
        return transacao(true);
    }

    bool carregarVendas(vector<Venda>& vendas) {
        vendas.clear();
        if (!db) return false;
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "SELECT produto_id, produto_nome, quantidade, cliente "
            "FROM vendas ORDER BY id";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            vendas.push_back({
                sqlite3_column_int(stmt, 0),
                reinterpretacaoTexto(stmt, 1),
                sqlite3_column_int(stmt, 2),
                reinterpretacaoTexto(stmt, 3)
            });
        }
        const int resultado = sqlite3_finalize(stmt);
        return resultado == SQLITE_OK;
    }

    bool salvarVendas(const vector<Venda>& vendas) {
        if (!db) return false;
        if (!transacaoInicio()) return false;
        if (!executar("DELETE FROM vendas")) {
            transacao(false);
            return false;
        }
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "INSERT INTO vendas(produto_id, produto_nome, quantidade, cliente) "
            "VALUES (?, ?, ?, ?)";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            transacao(false);
            return false;
        }
        for (const auto& venda : vendas) {
            sqlite3_reset(stmt);
            sqlite3_clear_bindings(stmt);
            sqlite3_bind_int(stmt, 1, venda.produtoId);
            sqlite3_bind_text(stmt, 2, venda.item.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 3, venda.quantidade);
            sqlite3_bind_text(stmt, 4, venda.cliente.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                transacao(false);
                return false;
            }
        }
        sqlite3_finalize(stmt);
        return transacao(true);
    }

    bool salvarTudo(const vector<ItemEstoque>& estoque,
                    const vector<Venda>& vendas) {
        if (!db) return false;
        if (!transacaoInicio()) return false;
        if (!executar("DELETE FROM vendas") ||
            !executar("DELETE FROM itens")) {
            transacao(false);
            return false;
        }
        if (!inserirItens(estoque) || !inserirVendas(vendas)) {
            transacao(false);
            return false;
        }
        return transacao(true);
    }

    bool criarCopiaSegura(const string& destino) const {
        if (!db) return false;
        sqlite3* copia = nullptr;
        if (sqlite3_open(destino.c_str(), &copia) != SQLITE_OK) {
            if (copia) sqlite3_close(copia);
            return false;
        }
        sqlite3_backup* backup = sqlite3_backup_init(copia, "main", db, "main");
        if (!backup) {
            sqlite3_close(copia);
            return false;
        }
        const int resultado = sqlite3_backup_step(backup, -1);
        const int finalizado = sqlite3_backup_finish(backup);
        const int fechamento = sqlite3_close(copia);
        const bool ok = resultado == SQLITE_DONE &&
                        finalizado == SQLITE_OK &&
                        fechamento == SQLITE_OK;
        if (!ok) remove(destino.c_str());
        return ok;
    }

    bool restaurarCopia(const string& origem, string* aviso = nullptr) {
        if (!filesystem::exists(origem)) {
            if (aviso) *aviso = "O arquivo do backup não foi encontrado.";
            return false;
        }

        sqlite3* validacao = nullptr;
        if (sqlite3_open_v2(origem.c_str(), &validacao,
                            SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
            if (validacao) sqlite3_close(validacao);
            if (aviso) *aviso = "O backup não pôde ser aberto como um banco SQLite.";
            return false;
        }
        const bool valido = validarBanco(validacao);
        sqlite3_close(validacao);
        if (!valido) {
            if (aviso) {
                *aviso = "O backup está corrompido ou tem estrutura incompatível; "
                         "o banco local foi preservado.";
            }
            return false;
        }

        fechar();
        string caminhoAntigo = string(config::ARQ_SQLITE) + ".anterior";
        error_code erro;
        bool existeAntigo = filesystem::exists(caminhoAntigo, erro);
        if (erro) {
            abrir();
            return false;
        }
        if (existeAntigo) {
            unsigned int sequencia = 1;
            while (existeAntigo) {
                caminhoAntigo = string(config::ARQ_SQLITE) +
                                ".anterior." + to_string(sequencia++);
                existeAntigo = filesystem::exists(caminhoAntigo, erro);
                if (erro) {
                    abrir();
                    return false;
                }
            }
        }
        const filesystem::path antigo(caminhoAntigo);
        const bool bancoAtualExiste =
            filesystem::exists(config::ARQ_SQLITE, erro);
        if (erro) {
            abrir();
            if (aviso) *aviso = "Não foi possível verificar o banco local.";
            return false;
        }
        if (bancoAtualExiste) {
            filesystem::rename(config::ARQ_SQLITE, antigo, erro);
            if (erro) {
                abrir();
                if (aviso) *aviso = "Não foi possível preservar o banco local.";
                return false;
            }
        }
        filesystem::rename(origem, config::ARQ_SQLITE, erro);
        if (erro) {
            const bool restaurado = restaurarAnterior(antigo, bancoAtualExiste);
            if (restaurado) abrir();
            if (aviso) {
                *aviso = restaurado
                             ? "Não foi possível instalar o backup; o banco local "
                               "original foi restaurado."
                             : "Não foi possível instalar o backup nem reabrir "
                               "o banco local. A cópia anterior foi preservada em " +
                                   antigo.string() + ".";
            }
            return false;
        }
        if (!abrir()) {
            remove(config::ARQ_SQLITE.c_str());
            const bool restaurado = restaurarAnterior(antigo, bancoAtualExiste);
            if (restaurado) abrir();
            if (aviso) {
                *aviso = restaurado
                             ? "O backup não pôde ser aberto; o banco local "
                               "original foi restaurado."
                             : "O backup e o banco local não puderam ser abertos. "
                               "A cópia anterior foi preservada em " +
                                   antigo.string() + ".";
            }
            return false;
        }
        filesystem::remove(antigo, erro);
        if (erro && aviso) {
            *aviso = "O banco foi restaurado, mas a cópia anterior foi "
                     "mantida em " + antigo.string() + ".";
        }
        return true;
    }

private:
    sqlite3* db = nullptr;

    bool restaurarAnterior(const filesystem::path& antigo,
                           bool bancoOriginalExistia) {
        if (!bancoOriginalExistia) return true;
        error_code erro;
        if (!filesystem::exists(antigo, erro) || erro) return false;
        filesystem::rename(antigo, config::ARQ_SQLITE, erro);
        return !erro;
    }

    bool semTabelasDoSistema(bool& resultado) {
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "SELECT COUNT(*) FROM sqlite_master "
            "WHERE type='table' AND name IN ('itens', 'vendas')";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        const int passo = sqlite3_step(stmt);
        if (passo == SQLITE_ROW) {
            resultado = sqlite3_column_int(stmt, 0) == 0;
        }
        const int finalizado = sqlite3_finalize(stmt);
        return passo == SQLITE_ROW && finalizado == SQLITE_OK;
    }

    bool migrarArquivosAntigos() {
        vector<ItemEstoque> estoqueAntigo;
        vector<Venda> vendasAntigas;
        if (!lerEstoqueAntigo(estoqueAntigo) ||
            !lerVendasAntigas(vendasAntigas)) {
            return false;
        }

        sort(estoqueAntigo.begin(), estoqueAntigo.end(),
             [](const auto& a, const auto& b) { return a.id < b.id; });
        for (auto& venda : vendasAntigas) {
            if (venda.produtoId > 0) {
                const auto item = find_if(
                    estoqueAntigo.begin(), estoqueAntigo.end(),
                    [&](const ItemEstoque& candidato) {
                        return candidato.id == venda.produtoId;
                    });
                if (item == estoqueAntigo.end()) return false;
                venda.item = item->nome;
                continue;
            }
            const auto item = find_if(
                estoqueAntigo.begin(), estoqueAntigo.end(),
                [&](const ItemEstoque& candidato) {
                    return candidato.nome == aparar(venda.item);
                });
            if (item == estoqueAntigo.end()) return false;
            venda.produtoId = item->id;
            venda.item = item->nome;
        }

        if (estoqueAntigo.empty() && vendasAntigas.empty()) return true;
        if (!transacaoInicio()) return false;
        if (!inserirItens(estoqueAntigo) || !inserirVendas(vendasAntigas)) {
            transacao(false);
            return false;
        }
        return transacao(true);
    }

    bool lerEstoqueAntigo(vector<ItemEstoque>& estoque) {
        if (!filesystem::exists("estoque.txt")) return true;
        ifstream arquivo("estoque.txt");
        if (!arquivo.is_open()) return false;

        int proximoId = 1;
        string linha;
        while (getline(arquivo, linha)) {
            if (aparar(linha).empty()) continue;
            const auto campos = separar(linha, '|');
            if (campos.size() < 2) continue;

            int id = 0;
            int quantidade = 0;
            string nome;
            string categoria;
            string observacao;
            if (campos.size() >= 5) {
                if (!inteiroValido(campos[0], id) || id <= 0 ||
                    !inteiroValido(campos[3], quantidade)) {
                    continue;
                }
                nome = aparar(campos[1]);
                categoria = aparar(campos[2]);
                observacao = aparar(campos[4]);
            } else {
                if (!inteiroValido(campos[1], quantidade)) continue;
                nome = aparar(campos[0]);
                observacao = campos.size() >= 3 ? aparar(campos[2]) : "";
                while (any_of(estoque.begin(), estoque.end(),
                              [proximoId](const auto& item) {
                                  return item.id == proximoId;
                              })) {
                    if (proximoId == numeric_limits<int>::max()) return false;
                    ++proximoId;
                }
                id = proximoId;
                if (proximoId < numeric_limits<int>::max()) ++proximoId;
            }
            if (quantidade < 0 || nome.empty() ||
                any_of(estoque.begin(), estoque.end(),
                       [id](const auto& item) { return item.id == id; })) {
                continue;
            }
            estoque.push_back({id, nome, categoria, quantidade, observacao});
            if (id >= proximoId && id < numeric_limits<int>::max()) {
                proximoId = id + 1;
            }
        }
        return !arquivo.bad();
    }

    bool lerVendasAntigas(vector<Venda>& vendas) {
        if (!filesystem::exists("vendas_semana.txt")) return true;
        ifstream arquivo("vendas_semana.txt");
        if (!arquivo.is_open()) return false;

        string linha;
        while (getline(arquivo, linha)) {
            if (aparar(linha).empty()) continue;
            const auto campos = separar(linha, '|');
            if (campos.size() < 3) continue;

            int produtoId = 0;
            int quantidade = 0;
            string item;
            string cliente;
            if (campos.size() >= 4) {
                if (!inteiroValido(campos[0], produtoId) || produtoId <= 0 ||
                    !inteiroValido(campos[2], quantidade)) {
                    continue;
                }
                item = aparar(campos[1]);
                cliente = aparar(campos[3]);
            } else {
                if (!inteiroValido(campos[1], quantidade)) continue;
                item = aparar(campos[0]);
                cliente = aparar(campos[2]);
            }
            if (item.empty() || cliente.empty() || quantidade <= 0) continue;
            vendas.push_back({produtoId, item, quantidade, cliente});
        }
        return !arquivo.bad();
    }

    bool validarBanco(sqlite3* banco) {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(banco, "PRAGMA quick_check", -1, &stmt,
                               nullptr) != SQLITE_OK) {
            return false;
        }
        const int passo = sqlite3_step(stmt);
        const bool integridadeOk =
            passo == SQLITE_ROW &&
            reinterpretacaoTexto(stmt, 0) == "ok" &&
            sqlite3_step(stmt) == SQLITE_DONE;
        sqlite3_finalize(stmt);
        if (!integridadeOk) return false;

        const char* tabelas[] = {"itens", "vendas"};
        for (const char* tabela : tabelas) {
            const string consulta =
                "SELECT 1 FROM sqlite_master "
                "WHERE type='table' AND name='" + string(tabela) + "'";
            stmt = nullptr;
            if (sqlite3_prepare_v2(banco, consulta.c_str(), -1, &stmt,
                                   nullptr) != SQLITE_OK) {
                return false;
            }
            const bool tabelaValida = sqlite3_step(stmt) == SQLITE_ROW;
            sqlite3_finalize(stmt);
            if (!tabelaValida) return false;
        }

        const char* consultas[] = {
            "SELECT id, nome, categoria, quantidade, observacao "
            "FROM itens LIMIT 0",
            "SELECT produto_id, produto_nome, quantidade, cliente "
            "FROM vendas LIMIT 0",
            "SELECT 1 FROM itens WHERE "
            "typeof(id)!='integer' OR id<=0 OR "
            "typeof(nome)!='text' OR length(trim(nome))=0 OR "
            "typeof(categoria)!='text' OR "
            "typeof(quantidade)!='integer' OR quantidade<0 OR "
            "quantidade>2147483647 OR typeof(observacao)!='text' LIMIT 1",
            "SELECT 1 FROM vendas WHERE "
            "typeof(produto_id)!='integer' OR produto_id<=0 OR "
            "typeof(produto_nome)!='text' OR length(trim(produto_nome))=0 OR "
            "typeof(quantidade)!='integer' OR quantidade<=0 OR "
            "quantidade>2147483647 OR typeof(cliente)!='text' OR "
            "length(trim(cliente))=0 LIMIT 1",
            "SELECT 1 FROM vendas v LEFT JOIN itens i "
            "ON i.id=v.produto_id WHERE i.id IS NULL LIMIT 1"
        };
        for (size_t i = 0; i < 2; ++i) {
            stmt = nullptr;
            if (sqlite3_prepare_v2(banco, consultas[i], -1, &stmt, nullptr) !=
                SQLITE_OK) {
                return false;
            }
            const bool consultaValida = sqlite3_step(stmt) == SQLITE_DONE;
            sqlite3_finalize(stmt);
            if (!consultaValida) return false;
        }
        for (size_t i = 2; i < 5; ++i) {
            stmt = nullptr;
            if (sqlite3_prepare_v2(banco, consultas[i], -1, &stmt, nullptr) !=
                SQLITE_OK) {
                return false;
            }
            const bool dadosValidos = sqlite3_step(stmt) == SQLITE_DONE;
            sqlite3_finalize(stmt);
            if (!dadosValidos) return false;
        }

        stmt = nullptr;
        if (sqlite3_prepare_v2(banco, "PRAGMA foreign_key_check", -1, &stmt,
                               nullptr) != SQLITE_OK) {
            return false;
        }
        const bool chavesValidas = sqlite3_step(stmt) == SQLITE_DONE;
        sqlite3_finalize(stmt);
        return chavesValidas;
    }

    void fechar() {
        if (db) {
            sqlite3_close(db);
            db = nullptr;
        }
    }

    string reinterpretacaoTexto(sqlite3_stmt* stmt, int coluna) const {
        const unsigned char* texto = sqlite3_column_text(stmt, coluna);
        return texto ? reinterpret_cast<const char*>(texto) : "";
    }

    bool executar(const char* sql) {
        char* erro = nullptr;
        const int resultado = sqlite3_exec(db, sql, nullptr, nullptr, &erro);
        if (erro) sqlite3_free(erro);
        return resultado == SQLITE_OK;
    }

    bool transacao(bool confirmar) {
        if (!confirmar) return executar("ROLLBACK");
        if (executar("COMMIT")) return true;
        executar("ROLLBACK");
        return false;
    }

    bool criarSchema() {
        if (!executar("PRAGMA foreign_keys = ON;") ||
            !transacaoInicio()) {
            return false;
        }
        const char* schema =
            "CREATE TABLE IF NOT EXISTS itens("
            "id INTEGER PRIMARY KEY,"
            "nome TEXT NOT NULL,"
            "categoria TEXT NOT NULL DEFAULT '',"
            "quantidade INTEGER NOT NULL CHECK(quantidade >= 0),"
            "observacao TEXT NOT NULL DEFAULT '');"
            "CREATE TABLE IF NOT EXISTS vendas("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "produto_id INTEGER NOT NULL,"
            "produto_nome TEXT NOT NULL,"
            "quantidade INTEGER NOT NULL CHECK(quantidade > 0),"
            "cliente TEXT NOT NULL,"
            "FOREIGN KEY(produto_id) REFERENCES itens(id));";
        if (!executar(schema)) {
            transacao(false);
            return false;
        }
        return transacao(true);
    }

    bool transacaoInicio() {
        return executar("BEGIN IMMEDIATE");
    }

    bool inserirItens(const vector<ItemEstoque>& estoque) {
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "INSERT INTO itens(id, nome, categoria, quantidade, observacao) "
            "VALUES (?, ?, ?, ?, ?)";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        for (const auto& item : estoque) {
            sqlite3_reset(stmt);
            sqlite3_clear_bindings(stmt);
            sqlite3_bind_int(stmt, 1, item.id);
            sqlite3_bind_text(stmt, 2, item.nome.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, item.categoria.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 4, item.quantidade);
            sqlite3_bind_text(stmt, 5, item.observacao.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                return false;
            }
        }
        return sqlite3_finalize(stmt) == SQLITE_OK;
    }

    bool inserirVendas(const vector<Venda>& vendas) {
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "INSERT INTO vendas(produto_id, produto_nome, quantidade, cliente) "
            "VALUES (?, ?, ?, ?)";
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        for (const auto& venda : vendas) {
            sqlite3_reset(stmt);
            sqlite3_clear_bindings(stmt);
            sqlite3_bind_int(stmt, 1, venda.produtoId);
            sqlite3_bind_text(stmt, 2, venda.item.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 3, venda.quantidade);
            sqlite3_bind_text(stmt, 4, venda.cliente.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) != SQLITE_DONE) {
                sqlite3_finalize(stmt);
                return false;
            }
        }
        return sqlite3_finalize(stmt) == SQLITE_OK;
    }
};
