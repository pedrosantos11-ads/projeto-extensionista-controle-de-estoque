#include "google_drive.hpp"

#include <array>
#include <algorithm>
#include <csignal>
#include <cstdint>
#include <regex>
#include <string>
#include <vector>

#include <openssl/evp.h>
#include <openssl/rand.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <wincred.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace std;

#ifndef GOOGLE_DRIVE_CLIENT_ID
#define GOOGLE_DRIVE_CLIENT_ID ""
#endif
#ifndef GOOGLE_DRIVE_CLIENT_SECRET
#define GOOGLE_DRIVE_CLIENT_SECRET ""
#endif

namespace {
const string clientId = GOOGLE_DRIVE_CLIENT_ID;
const string clientSecret = GOOGLE_DRIVE_CLIENT_SECRET;
const string scope = "https://www.googleapis.com/auth/drive.file";

string valorCurl(const string& valor) {
    string resultado = "\"";
    for (char caractere : valor) {
        if (caractere == '\\' || caractere == '"') resultado += '\\';
        resultado += caractere;
    }
    resultado += "\"";
    return resultado;
}

string linhaCurl(const string& chave, const string& valor) {
    return chave + " = " + valorCurl(valor) + "\n";
}

string primeiraCaptura(const string& texto, const regex& expressao) {
    smatch coincidencia;
    if (regex_search(texto, coincidencia, expressao) &&
        coincidencia.size() > 1) {
        return coincidencia[1].str();
    }
    return "";
}

string base64Url(const unsigned char* dados, size_t tamanho) {
    static const char tabela[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    string resultado;
    resultado.reserve((tamanho * 4 + 2) / 3);
    for (size_t i = 0; i < tamanho; i += 3) {
        const uint32_t a = dados[i];
        const uint32_t b = i + 1 < tamanho ? dados[i + 1] : 0;
        const uint32_t c = i + 2 < tamanho ? dados[i + 2] : 0;
        const uint32_t bloco = (a << 16) | (b << 8) | c;
        resultado += tabela[(bloco >> 18) & 63];
        resultado += tabela[(bloco >> 12) & 63];
        if (i + 1 < tamanho) resultado += tabela[(bloco >> 6) & 63];
        if (i + 2 < tamanho) resultado += tabela[bloco & 63];
    }
    return resultado;
}

bool aleatorioUrl(string& resultado, size_t tamanho) {
    vector<unsigned char> dados(tamanho);
    if (RAND_bytes(dados.data(), static_cast<int>(dados.size())) != 1) {
        return false;
    }
    resultado = base64Url(dados.data(), dados.size());
    return true;
}

string urlEncode(const string& texto) {
    static const char hex[] = "0123456789ABCDEF";
    string resultado;
    for (unsigned char caractere : texto) {
        if ((caractere >= 'a' && caractere <= 'z') ||
            (caractere >= 'A' && caractere <= 'Z') ||
            (caractere >= '0' && caractere <= '9') ||
            caractere == '-' || caractere == '_' ||
            caractere == '.' || caractere == '~') {
            resultado += static_cast<char>(caractere);
        } else {
            resultado += '%';
            resultado += hex[caractere >> 4];
            resultado += hex[caractere & 15];
        }
    }
    return resultado;
}

int hexDigit(char caractere) {
    if (caractere >= '0' && caractere <= '9') return caractere - '0';
    if (caractere >= 'a' && caractere <= 'f') return caractere - 'a' + 10;
    if (caractere >= 'A' && caractere <= 'F') return caractere - 'A' + 10;
    return -1;
}

string urlDecode(const string& texto) {
    string resultado;
    for (size_t i = 0; i < texto.size(); ++i) {
        if (texto[i] == '+' ) {
            resultado += ' ';
        } else if (texto[i] == '%' && i + 2 < texto.size()) {
            const int alto = hexDigit(texto[i + 1]);
            const int baixo = hexDigit(texto[i + 2]);
            if (alto >= 0 && baixo >= 0) {
                resultado += static_cast<char>((alto << 4) | baixo);
                i += 2;
            } else {
                resultado += texto[i];
            }
        } else {
            resultado += texto[i];
        }
    }
    return resultado;
}

string parametroUrl(const string& consulta, const string& nome) {
    size_t inicio = 0;
    while (inicio <= consulta.size()) {
        const size_t fim = consulta.find('&', inicio);
        const string par = consulta.substr(
            inicio, fim == string::npos ? string::npos : fim - inicio);
        const size_t separador = par.find('=');
        if (separador != string::npos &&
            urlDecode(par.substr(0, separador)) == nome) {
            return urlDecode(par.substr(separador + 1));
        }
        if (fim == string::npos) break;
        inicio = fim + 1;
    }
    return "";
}

string uriCallback(const string& requisicao) {
    const size_t fimLinha = requisicao.find("\r\n");
    const string linha = requisicao.substr(0, fimLinha);
    const size_t inicioPath = linha.find(' ');
    if (inicioPath == string::npos) return "";
    const size_t fimPath = linha.find(' ', inicioPath + 1);
    if (fimPath == string::npos) return "";
    const string caminho = linha.substr(inicioPath + 1,
                                        fimPath - inicioPath - 1);
    if (caminho.empty() || caminho[0] != '/') return "";
    const size_t inicioConsulta = caminho.find('?');
    if (inicioConsulta == string::npos) return "";
    return caminho.substr(inicioConsulta + 1);
}

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket socketInvalido = INVALID_SOCKET;

void fecharSocket(Socket socket) {
    if (socket != socketInvalido) closesocket(socket);
}

bool iniciarSockets() {
    static const bool iniciado = [] {
        WSADATA dados{};
        return WSAStartup(MAKEWORD(2, 2), &dados) == 0;
    }();
    return iniciado;
}

bool abrirNavegador(const string& url, string& erro) {
    const int tamanho = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1,
                                             nullptr, 0);
    if (tamanho <= 0) {
        erro = "Não foi possível preparar o endereço de autorização.";
        return false;
    }
    wstring urlWide(static_cast<size_t>(tamanho), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, urlWide.data(), tamanho);
    const auto resultado = reinterpret_cast<intptr_t>(
        ShellExecuteW(nullptr, L"open", urlWide.c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL));
    if (resultado <= 32) {
        erro = "Não foi possível abrir o navegador padrão.";
        return false;
    }
    return true;
}

bool salvarRefreshToken(const string& token, string& erro) {
    CREDENTIALW credencial{};
    const wstring alvo = L"ProjetoExtensionista.GoogleDrive";
    credencial.Type = CRED_TYPE_GENERIC;
    credencial.TargetName = const_cast<LPWSTR>(alvo.c_str());
    credencial.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credencial.CredentialBlobSize = static_cast<DWORD>(token.size());
    credencial.CredentialBlob = reinterpret_cast<LPBYTE>(
        const_cast<char*>(token.data()));
    if (!CredWriteW(&credencial, 0)) {
        erro = "O Windows não conseguiu salvar a autorização no Gerenciador de Credenciais.";
        return false;
    }
    return true;
}

bool lerRefreshToken(string& token, string& erro) {
    PCREDENTIALW credencial = nullptr;
    if (!CredReadW(L"ProjetoExtensionista.GoogleDrive", CRED_TYPE_GENERIC,
                   0, &credencial)) {
        if (GetLastError() == ERROR_NOT_FOUND) return true;
        erro = "O Windows não conseguiu ler o Gerenciador de Credenciais.";
        return false;
    }
    token.assign(reinterpret_cast<const char*>(credencial->CredentialBlob),
                 credencial->CredentialBlobSize);
    CredFree(credencial);
    return true;
}
#else
using Socket = int;
constexpr Socket socketInvalido = -1;

void fecharSocket(Socket socket) {
    if (socket != socketInvalido) close(socket);
}

bool iniciarSockets() {
    return true;
}

bool abrirNavegador(const string& url, string& erro) {
    const pid_t pid = fork();
    if (pid < 0) {
        erro = "Não foi possível abrir o navegador.";
        return false;
    }
    if (pid == 0) {
        execlp("xdg-open", "xdg-open", url.c_str(), nullptr);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) ||
        WEXITSTATUS(status) != 0) {
        erro = "Não foi possível abrir o navegador padrão (xdg-open).";
        return false;
    }
    return true;
}

#endif

bool receberCallback(Socket servidor, string& consulta, string& erro) {
    fd_set leitura;
    FD_ZERO(&leitura);
    FD_SET(servidor, &leitura);
    timeval limite{};
    limite.tv_sec = 180;
#ifdef _WIN32
    const int pronto = select(0, &leitura, nullptr, nullptr, &limite);
#else
    const int pronto = select(servidor + 1, &leitura, nullptr, nullptr, &limite);
#endif
    if (pronto <= 0) {
        erro = pronto == 0
                   ? "A autorização expirou antes de ser concluída."
                   : "Não foi possível aguardar a resposta do navegador.";
        return false;
    }

    Socket cliente = accept(servidor, nullptr, nullptr);
    if (cliente == socketInvalido) {
        erro = "Não foi possível receber a resposta do navegador.";
        return false;
    }

    array<char, 8192> buffer{};
#ifdef _WIN32
    const int lidos = recv(cliente, buffer.data(),
                           static_cast<int>(buffer.size()), 0);
#else
    const ssize_t lidos = recv(cliente, buffer.data(), buffer.size(), 0);
#endif
    const string requisicao = lidos > 0
                                  ? string(buffer.data(),
                                           static_cast<size_t>(lidos))
                                  : "";
    consulta = uriCallback(requisicao);

    const string corpoPagina =
        "<!doctype html><meta charset=\"utf-8\"><title>Autorizado</title>"
        "<p>Autorização concluída. Você pode fechar esta página e voltar ao sistema.</p>";
    const string pagina =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Connection: close\r\n"
        "Content-Length: " + to_string(corpoPagina.size()) + "\r\n\r\n" +
        corpoPagina;
    size_t enviado = 0;
    while (enviado < pagina.size()) {
#ifdef _WIN32
        const int tamanho = send(
            cliente, pagina.data() + enviado,
            static_cast<int>(pagina.size() - enviado), 0);
#else
        const ssize_t tamanho = send(
            cliente, pagina.data() + enviado, pagina.size() - enviado, 0);
#endif
        if (tamanho <= 0) break;
        enviado += static_cast<size_t>(tamanho);
    }
    fecharSocket(cliente);

    if (consulta.empty()) {
        erro = "O navegador retornou uma resposta OAuth inválida.";
        return false;
    }
    return true;
}

bool criarDesafioPkce(string& verifier, string& challenge, string& erro) {
    if (!aleatorioUrl(verifier, 32)) {
        erro = "Não foi possível gerar uma chave segura para a autorização.";
        return false;
    }
    array<unsigned char, EVP_MAX_MD_SIZE> hash{};
    unsigned int tamanhoHash = 0;
    if (EVP_Digest(verifier.data(), verifier.size(), hash.data(),
                   &tamanhoHash, EVP_sha256(), nullptr) != 1) {
        erro = "Não foi possível preparar a autorização segura.";
        return false;
    }
    challenge = base64Url(hash.data(), tamanhoHash);
    return true;
}

bool abrirServidorLocal(Socket& servidor, string& redirectUri, string& erro) {
    if (!iniciarSockets()) {
        erro = "Não foi possível inicializar a comunicação local.";
        return false;
    }
    servidor = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (servidor == socketInvalido) {
        erro = "Não foi possível iniciar o retorno local do OAuth.";
        return false;
    }
    sockaddr_in endereco{};
    endereco.sin_family = AF_INET;
    endereco.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    endereco.sin_port = 0;
    if (bind(servidor, reinterpret_cast<sockaddr*>(&endereco),
             sizeof(endereco)) != 0 ||
        listen(servidor, 1) != 0) {
        fecharSocket(servidor);
        servidor = socketInvalido;
        erro = "Não foi possível reservar uma porta local para o login.";
        return false;
    }
#ifdef _WIN32
    int tamanho = sizeof(endereco);
#else
    socklen_t tamanho = sizeof(endereco);
#endif
    if (getsockname(servidor, reinterpret_cast<sockaddr*>(&endereco),
                    &tamanho) != 0) {
        fecharSocket(servidor);
        servidor = socketInvalido;
        erro = "Não foi possível determinar a porta local do login.";
        return false;
    }
    redirectUri = "http://127.0.0.1:" +
                  to_string(ntohs(endereco.sin_port));
    return true;
}

#ifndef _WIN32
void ignorarPipeFechado() {
    static const bool ignorado = signal(SIGPIPE, SIG_IGN) != SIG_ERR;
    (void)ignorado;
}

bool executarSecretTool(const vector<string>& argumentos,
                        const string& entrada,
                        string& saida,
                        string& erro) {
    int entradaPipe[2];
    int saidaPipe[2];
    if (pipe(entradaPipe) != 0) {
        erro = "Não foi possível acessar o cofre de credenciais do sistema.";
        return false;
    }
    if (pipe(saidaPipe) != 0) {
        close(entradaPipe[0]);
        close(entradaPipe[1]);
        erro = "Não foi possível acessar o cofre de credenciais do sistema.";
        return false;
    }

    vector<char*> argv;
    argv.reserve(argumentos.size() + 1);
    for (const string& argumento : argumentos) {
        argv.push_back(const_cast<char*>(argumento.c_str()));
    }
    argv.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0) {
        close(entradaPipe[0]);
        close(entradaPipe[1]);
        close(saidaPipe[0]);
        close(saidaPipe[1]);
        erro = "Não foi possível iniciar o cofre de credenciais do sistema.";
        return false;
    }
    if (pid == 0) {
        dup2(entradaPipe[0], STDIN_FILENO);
        dup2(saidaPipe[1], STDOUT_FILENO);
        dup2(saidaPipe[1], STDERR_FILENO);
        close(entradaPipe[0]);
        close(entradaPipe[1]);
        close(saidaPipe[0]);
        close(saidaPipe[1]);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(entradaPipe[0]);
    close(saidaPipe[1]);
    ignorarPipeFechado();
    size_t escrito = 0;
    while (escrito < entrada.size()) {
        const ssize_t quantidade = write(
            entradaPipe[1], entrada.data() + escrito,
            entrada.size() - escrito);
        if (quantidade <= 0) break;
        escrito += static_cast<size_t>(quantidade);
    }
    close(entradaPipe[1]);

    array<char, 1024> buffer{};
    while (true) {
        const ssize_t lidos = read(saidaPipe[0], buffer.data(), buffer.size());
        if (lidos <= 0) break;
        saida.append(buffer.data(), static_cast<size_t>(lidos));
    }
    close(saidaPipe[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    if (escrito != entrada.size() || !WIFEXITED(status) ||
        WEXITSTATUS(status) != 0) {
        erro = saida.empty()
                   ? "O cofre de credenciais do sistema não está disponível. "
                     "Instale e inicie um serviço Secret Service."
                   : saida;
        return false;
    }
    return true;
}

bool salvarRefreshToken(const string& token, string& erro) {
    string saida;
    const vector<string> argumentos = {
        "secret-tool", "store",
        "--label=Autorização do Google Drive - Controle de Estoque",
        "aplicacao", "controle-de-estoque"
    };
    return executarSecretTool(argumentos, token + "\n", saida, erro);
}

bool lerRefreshToken(string& token, string& erro) {
    string saida;
    const vector<string> argumentos = {
        "secret-tool", "lookup", "aplicacao", "controle-de-estoque"
    };
    if (!executarSecretTool(argumentos, "", saida, erro)) return false;
    while (!saida.empty() &&
           (saida.back() == '\n' || saida.back() == '\r')) {
        saida.pop_back();
    }
    token = saida;
    return true;
}
#endif

bool executarCurl(const string& configuracao, string& saida, string& erro) {
#ifdef _WIN32
    SECURITY_ATTRIBUTES seguranca{};
    seguranca.nLength = sizeof(seguranca);
    seguranca.bInheritHandle = TRUE;
    HANDLE entradaFilho = nullptr;
    HANDLE entradaPai = nullptr;
    HANDLE saidaPai = nullptr;
    HANDLE saidaFilho = nullptr;
    if (!CreatePipe(&entradaFilho, &entradaPai, &seguranca, 0) ||
        !CreatePipe(&saidaPai, &saidaFilho, &seguranca, 0)) {
        if (entradaFilho) CloseHandle(entradaFilho);
        if (entradaPai) CloseHandle(entradaPai);
        if (saidaPai) CloseHandle(saidaPai);
        if (saidaFilho) CloseHandle(saidaFilho);
        erro = "Não foi possível preparar a comunicação com o curl.";
        return false;
    }
    SetHandleInformation(entradaPai, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(saidaPai, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA inicializacao{};
    inicializacao.cb = sizeof(inicializacao);
    inicializacao.dwFlags = STARTF_USESTDHANDLES;
    inicializacao.hStdInput = entradaFilho;
    inicializacao.hStdOutput = saidaFilho;
    inicializacao.hStdError = saidaFilho;
    PROCESS_INFORMATION processo{};
    char comando[] =
        "curl.exe --silent --show-error --fail-with-body --location --config -";
    const BOOL iniciado = CreateProcessA(
        nullptr, comando, nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
        nullptr, &inicializacao, &processo);
    CloseHandle(entradaFilho);
    CloseHandle(saidaFilho);
    if (!iniciado) {
        CloseHandle(entradaPai);
        CloseHandle(saidaPai);
        erro = "Não foi possível iniciar curl.exe.";
        return false;
    }

    size_t escrito = 0;
    bool falhaEscrita = false;
    while (escrito < configuracao.size()) {
        DWORD quantidade = 0;
        const DWORD restante = static_cast<DWORD>(min<size_t>(
            configuracao.size() - escrito, 1u << 20));
        if (!WriteFile(entradaPai, configuracao.data() + escrito,
                       restante, &quantidade, nullptr) ||
            quantidade == 0) {
            falhaEscrita = true;
            break;
        }
        escrito += quantidade;
    }
    CloseHandle(entradaPai);

    array<char, 4096> buffer{};
    while (true) {
        DWORD lidos = 0;
        if (!ReadFile(saidaPai, buffer.data(),
                      static_cast<DWORD>(buffer.size()), &lidos, nullptr) ||
            lidos == 0) {
            break;
        }
        saida.append(buffer.data(), lidos);
    }
    CloseHandle(saidaPai);
    WaitForSingleObject(processo.hProcess, INFINITE);
    DWORD status = 0;
    GetExitCodeProcess(processo.hProcess, &status);
    CloseHandle(processo.hThread);
    CloseHandle(processo.hProcess);
    if (falhaEscrita || status != 0) {
        erro = saida.empty() ? "Falha na comunicação com o Google Drive."
                             : saida;
        return false;
    }
    return true;
#else
    ignorarPipeFechado();
    int entrada[2];
    int saidaPipe[2];
    if (pipe(entrada) != 0) {
        erro = "Não foi possível preparar a comunicação com o curl.";
        return false;
    }
    if (pipe(saidaPipe) != 0) {
        close(entrada[0]);
        close(entrada[1]);
        erro = "Não foi possível preparar a comunicação com o curl.";
        return false;
    }

    const pid_t pid = fork();
    if (pid < 0) {
        close(entrada[0]);
        close(entrada[1]);
        close(saidaPipe[0]);
        close(saidaPipe[1]);
        erro = "Não foi possível iniciar o curl.";
        return false;
    }
    if (pid == 0) {
        dup2(entrada[0], STDIN_FILENO);
        dup2(saidaPipe[1], STDOUT_FILENO);
        dup2(saidaPipe[1], STDERR_FILENO);
        close(entrada[0]);
        close(entrada[1]);
        close(saidaPipe[0]);
        close(saidaPipe[1]);
        execlp("curl", "curl", "--silent", "--show-error", "--fail-with-body",
               "--location", "--config", "-", nullptr);
        _exit(127);
    }

    close(entrada[0]);
    close(saidaPipe[1]);
    size_t escrito = 0;
    while (escrito < configuracao.size()) {
        const ssize_t quantidade = write(
            entrada[1], configuracao.data() + escrito,
            configuracao.size() - escrito);
        if (quantidade <= 0) break;
        escrito += static_cast<size_t>(quantidade);
    }
    close(entrada[1]);

    array<char, 4096> buffer{};
    while (true) {
        const ssize_t lidos = read(saidaPipe[0], buffer.data(), buffer.size());
        if (lidos <= 0) break;
        saida.append(buffer.data(), static_cast<size_t>(lidos));
    }
    close(saidaPipe[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    if (escrito != configuracao.size() || !WIFEXITED(status) ||
        WEXITSTATUS(status) != 0) {
        erro = saida.empty() ? "Falha na comunicação com o Google Drive."
                             : saida;
        return false;
    }
    return true;
#endif
}

bool obterCodigoAutorizacao(string& codigo, string& refreshToken,
                            string& erro) {
    if (clientId.empty()) {
        erro = "O aplicativo ainda não foi configurado com um Client ID OAuth "
               "de aplicativo para computador.";
        return false;
    }
    if (clientSecret.empty()) {
        erro = "O aplicativo ainda não foi configurado com um Client Secret "
               "OAuth de aplicativo para computador.";
        return false;
    }
    string verifier;
    string challenge;
    string state;
    if (!criarDesafioPkce(verifier, challenge, erro) ||
        !aleatorioUrl(state, 32)) {
        if (erro.empty()) {
            erro = "Não foi possível iniciar a autorização segura.";
        }
        return false;
    }

    Socket servidor = socketInvalido;
    string redirectUri;
    if (!abrirServidorLocal(servidor, redirectUri, erro)) return false;

    const string url =
        "https://accounts.google.com/o/oauth2/v2/auth?client_id=" +
        urlEncode(clientId) + "&redirect_uri=" + urlEncode(redirectUri) +
        "&response_type=code&scope=" + urlEncode(scope) +
        "&access_type=offline&prompt=consent&code_challenge=" +
        urlEncode(challenge) + "&code_challenge_method=S256&state=" +
        urlEncode(state);
    if (!abrirNavegador(url, erro)) {
        fecharSocket(servidor);
        return false;
    }

    string consulta;
    const bool recebeu = receberCallback(servidor, consulta, erro);
    fecharSocket(servidor);
    if (!recebeu) return false;

    const string recebidoState = parametroUrl(consulta, "state");
    const string erroOAuth = parametroUrl(consulta, "error");
    if (recebidoState != state) {
        erro = "A resposta do Google não correspondeu à solicitação de login.";
        return false;
    }
    if (!erroOAuth.empty()) {
        erro = "O Google não concluiu a autorização: " + erroOAuth + ".";
        return false;
    }
    codigo = parametroUrl(consulta, "code");
    if (codigo.empty()) {
        erro = "O Google não retornou o código de autorização.";
        return false;
    }

    string resposta;
    const string configuracao =
        linhaCurl("request", "POST") +
        linhaCurl("header", "Content-Type: application/x-www-form-urlencoded") +
        linhaCurl("data-urlencode", "client_id=" + clientId) +
        linhaCurl("data-urlencode", "client_secret=" + clientSecret) +
        linhaCurl("data-urlencode", "code=" + codigo) +
        linhaCurl("data-urlencode", "code_verifier=" + verifier) +
        linhaCurl("data-urlencode", "grant_type=authorization_code") +
        linhaCurl("data-urlencode", "redirect_uri=" + redirectUri) +
        linhaCurl("url", "https://oauth2.googleapis.com/token");
    if (!executarCurl(configuracao, resposta, erro)) return false;

    refreshToken = primeiraCaptura(
        resposta, regex("\\\"refresh_token\\\"\\s*:\\s*\\\"([^\\\"]+)\\\""));
    if (refreshToken.empty()) {
        erro = "O Google não forneceu uma autorização persistente. "
               "Tente conectar novamente e aceite as permissões.";
        return false;
    }
    return true;
}
}

bool GoogleDrive::conectar(string& erro) {
    string codigo;
    string refreshToken;
    if (!obterCodigoAutorizacao(codigo, refreshToken, erro)) return false;
    return salvarRefreshToken(refreshToken, erro);
}

bool GoogleDrive::configurado() const {
    string refreshToken;
    string erro;
    return lerRefreshToken(refreshToken, erro) && !refreshToken.empty();
}

bool GoogleDrive::obterToken(string& token, string& erro) {
    string refreshToken;
    if (!lerRefreshToken(refreshToken, erro)) return false;
    if (refreshToken.empty()) {
        if (!conectar(erro) ||
            !lerRefreshToken(refreshToken, erro) ||
            refreshToken.empty()) {
            return false;
        }
    }

    string resposta;
    const string configuracao =
        linhaCurl("request", "POST") +
        linhaCurl("header", "Content-Type: application/x-www-form-urlencoded") +
        linhaCurl("data-urlencode", "client_id=" + clientId) +
        linhaCurl("data-urlencode", "client_secret=" + clientSecret) +
        linhaCurl("data-urlencode", "refresh_token=" + refreshToken) +
        linhaCurl("data-urlencode", "grant_type=refresh_token") +
        linhaCurl("url", "https://oauth2.googleapis.com/token");
    if (!executarCurl(configuracao, resposta, erro)) {
        if (resposta.find("invalid_grant") != string::npos) {
            erro = "A autorização do Google Drive expirou ou foi revogada. "
                   "Conecte o Google Drive novamente.";
        }
        return false;
    }
    token = primeiraCaptura(
        resposta, regex("\\\"access_token\\\"\\s*:\\s*\\\"([^\\\"]+)\\\""));
    if (token.empty()) {
        erro = "O Google não retornou um token de acesso.";
        return false;
    }
    return true;
}

bool GoogleDrive::enviarArquivo(const string& caminhoLocal, string& erro) {
    string token;
    if (!obterToken(token, erro)) return false;

    string consulta;
    const string consultaConfiguracao =
        linhaCurl("header", "Authorization: Bearer " + token) +
        linhaCurl("url",
                  "https://www.googleapis.com/drive/v3/files"
                  "?q=name%3D%27estoque.db%27%20and%20trashed%3Dfalse"
                  "&fields=files%28id%2Cname%29");
    if (!executarCurl(consultaConfiguracao, consulta, erro)) return false;

    const string fileId = primeiraCaptura(
        consulta, regex("\\\"id\\\"\\s*:\\s*\\\"([^\\\"]+)\\\""));
    string resposta;
    string argumentos;
    if (fileId.empty()) {
        argumentos =
            linhaCurl("request", "POST") +
            linhaCurl("header", "Authorization: Bearer " + token) +
            linhaCurl("form",
                      "metadata={\"name\":\"estoque.db\"};type=application/json") +
            linhaCurl("form",
                      "file=@" + caminhoLocal +
                          ";type=application/octet-stream") +
            linhaCurl("url",
                      "https://www.googleapis.com/upload/drive/v3/files"
                      "?uploadType=multipart&fields=id");
    } else {
        argumentos =
            linhaCurl("request", "PATCH") +
            linhaCurl("header", "Authorization: Bearer " + token) +
            linhaCurl("header", "Content-Type: application/octet-stream") +
            linhaCurl("data-binary", "@" + caminhoLocal) +
            linhaCurl("url",
                      "https://www.googleapis.com/upload/drive/v3/files/" +
                          fileId + "?uploadType=media");
    }
    return executarCurl(argumentos, resposta, erro);
}

bool GoogleDrive::baixarArquivo(const string& caminhoDestino, string& erro) {
    string token;
    if (!obterToken(token, erro)) return false;

    string consulta;
    const string consultaConfiguracao =
        linhaCurl("header", "Authorization: Bearer " + token) +
        linhaCurl("url",
                  "https://www.googleapis.com/drive/v3/files"
                  "?q=name%3D%27estoque.db%27%20and%20trashed%3Dfalse"
                  "&fields=files%28id%2Cname%29");
    if (!executarCurl(consultaConfiguracao, consulta, erro)) return false;

    const string fileId = primeiraCaptura(
        consulta, regex("\\\"id\\\"\\s*:\\s*\\\"([^\\\"]+)\\\""));
    if (fileId.empty()) {
        erro = "Nenhum estoque.db foi encontrado no Google Drive.";
        return false;
    }

    string resposta;
    const string configuracao =
        linhaCurl("header", "Authorization: Bearer " + token) +
        linhaCurl("output", caminhoDestino) +
        linhaCurl("url",
                  "https://www.googleapis.com/drive/v3/files/" + fileId +
                      "?alt=media");
    return executarCurl(configuracao, resposta, erro);
}
