#pragma once

#include <string>

class GoogleDrive {
public:
    bool configurado() const;
    bool conectar(std::string& erro);
    bool enviarArquivo(const std::string& caminhoLocal,
                       std::string& erro);
    bool baixarArquivo(const std::string& caminhoDestino,
                       std::string& erro);

private:
    bool obterToken(std::string& token, std::string& erro);
};
