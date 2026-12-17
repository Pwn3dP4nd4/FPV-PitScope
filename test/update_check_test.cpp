// Aviso de version nueva en el escritorio (src/update_check.h): leer la respuesta de GitHub, comparar versiones y
// preguntar de verdad, con la respuesta en un fichero (file://, sin red).
//   update_check_test        sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

#include <cstdio>
#include <string>

#include "update_check.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

void reading() {
    // lo que contesta https://api.github.com/repos/<repo>/releases/latest (recortado)
    const QByteArray real = R"({"html_url":"https://github.com/x/y/releases/tag/v0.20.0","tag_name":"v0.20.0",
                                "name":"FPV-PitScope v0.20.0","draft":false,"prerelease":false})";
    check(updates::latestVersion(real) == QStringLiteral("0.20.0"), "respuesta: la version de la etiqueta, sin la v");
    check(updates::latestVersion(R"({"tag_name":"0.21.1"})") == QStringLiteral("0.21.1"), "respuesta: etiqueta sin v");
    check(!updates::latestVersion("<html>rate limit</html>"), "respuesta: no es JSON, nada");
    check(!updates::latestVersion(R"({"message":"Not Found"})"), "respuesta: sin etiqueta, nada");
    check(!updates::latestVersion(R"({"tag_name":"nightly"})"), "respuesta: etiqueta que no es version, nada");
    check(!updates::latestVersion(R"({"tag_name":"v1.0<script>"})"), "respuesta: etiqueta con mas cosas, nada");
}

void comparing() {
    check(updates::isNewer(QStringLiteral("0.20.0"), QStringLiteral("0.19.0")), "0.20.0 es mas nueva que 0.19.0");
    check(updates::isNewer(QStringLiteral("0.19.1"), QStringLiteral("0.19.0")), "0.19.1 es mas nueva que 0.19.0");
    check(updates::isNewer(QStringLiteral("1.0.0"), QStringLiteral("0.19.0")), "1.0.0 es mas nueva que 0.19.0");
    check(updates::isNewer(QStringLiteral("0.100.0"), QStringLiteral("0.99.0")), "por numeros, no por letras");
    check(!updates::isNewer(QStringLiteral("0.19.0"), QStringLiteral("0.19.0")), "la misma: no");
    check(!updates::isNewer(QStringLiteral("0.18.2"), QStringLiteral("0.19.0")), "una vieja: no");
}

// Pregunta a una URL (aqui, un fichero) y dice lo que hay; asincrono: espera a la senal o a 5 s
QStringList ask(const QByteArray &answer, const QString &current) {
    QTemporaryDir dir;
    QFile f(dir.filePath(QStringLiteral("latest.json")));
    f.open(QIODevice::WriteOnly);
    f.write(answer);
    f.close();
    updates::Checker c(current, QUrl::fromLocalFile(f.fileName()));
    QSignalSpy spy(&c, &updates::Checker::available);
    c.start();
    spy.wait(answer.isEmpty() ? 500 : 5000);
    if (spy.isEmpty()) spy.wait(500);  // por si llega tarde
    QStringList said;
    for (const auto &args : spy) said << args.value(0).toString();
    return said;
}

void checker() {
    check(ask(R"({"tag_name":"v0.20.0"})", QStringLiteral("0.19.0")) == QStringList{QStringLiteral("0.20.0")},
          "comprobador: hay una mas nueva, la dice");
    check(ask(R"({"tag_name":"v0.19.0"})", QStringLiteral("0.19.0")).isEmpty(), "comprobador: la misma, nada");
    check(ask("no json", QStringLiteral("0.19.0")).isEmpty(), "comprobador: respuesta rota, nada");
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    reading();
    comparing();
    checker();
    std::printf("\n%s\n", failures ? "FALLAN algunos casos" : "OK");
    return failures ? 1 : 0;
}
