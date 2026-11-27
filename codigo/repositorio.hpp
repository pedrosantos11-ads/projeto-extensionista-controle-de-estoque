#pragma once

#include "util.hpp"
#include <sqlite3.h>
#include <cstdio>
#include <filesystem>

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
        if (!criarSchema()) {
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
        while (sqlite3_step(existentesStmt) == SQLITE_ROW) {
            const int id = sqlite3_column_int(existentesStmt, 0);
            if (none_of(estoque.begin(), estoque.end(), [id](const ItemEstoque& item) {
                    return item.id == id;
                })) {
                idsAusentes.push_back(id);
            }
        }
        sqlite3_finalize(existentesStmt);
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
        sqlite3_backup_finish(backup);
        const bool ok = resultado == SQLITE_DONE && sqlite3_close(copia) == SQLITE_OK;
        if (!ok) remove(destino.c_str());
        return ok;
    }

    bool restaurarCopia(const string& origem) {
        if (!filesystem::exists(origem)) return false;

        sqlite3* validacao = nullptr;
        if (sqlite3_open_v2(origem.c_str(), &validacao,
                            SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
            if (validacao) sqlite3_close(validacao);
            return false;
        }
        sqlite3_stmt* stmt = nullptr;
        const char* sql =
            "SELECT 1 FROM sqlite_master "
            "WHERE type='table' AND name='itens'";
        bool valido = sqlite3_prepare_v2(validacao, sql, -1, &stmt, nullptr) == SQLITE_OK &&
                      sqlite3_step(stmt) == SQLITE_ROW;
        sqlite3_finalize(stmt);
        stmt = nullptr;
        if (valido) {
            valido = sqlite3_prepare_v2(
                         validacao,
                         "SELECT 1 FROM sqlite_master "
                         "WHERE type='table' AND name='vendas'",
                         -1, &stmt, nullptr) == SQLITE_OK &&
                     sqlite3_step(stmt) == SQLITE_ROW;
        }
        sqlite3_finalize(stmt);
        sqlite3_close(validacao);
        if (!valido) return false;

        fechar();
        const string antigo = string(config::ARQ_SQLITE) + ".anterior";
        remove(antigo.c_str());
        if (filesystem::exists(config::ARQ_SQLITE)) {
            filesystem::rename(config::ARQ_SQLITE, antigo);
        }
        error_code erro;
        filesystem::rename(origem, config::ARQ_SQLITE, erro);
        if (erro) {
            if (filesystem::exists(antigo)) {
                filesystem::rename(antigo, config::ARQ_SQLITE, erro);
            }
            return false;
        }
        if (!abrir()) {
            remove(config::ARQ_SQLITE.c_str());
            error_code rollback;
            if (filesystem::exists(antigo)) {
                filesystem::rename(antigo, config::ARQ_SQLITE, rollback);
            }
            return false;
        }
        remove(antigo.c_str());
        return true;
    }

private:
    sqlite3* db = nullptr;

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
        return executar(confirmar ? "COMMIT" : "ROLLBACK");
    }

    bool criarSchema() {
        const char* schema =
            "PRAGMA foreign_keys = ON;"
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
        return executar(schema);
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
