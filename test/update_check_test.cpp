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

#include "fake_rotorhazard.h"  // un servidor HTTP que contesta lo que se le diga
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
    const auto version = [](const QByteArray &json) {
        const auto r = updates::latestRelease(json, QStringLiteral("-linux-x64.tar.gz"));
        return r ? r->version : QString();
    };
    check(version(real) == QStringLiteral("0.20.0"), "respuesta: la version de la etiqueta, sin la v");
    check(version(R"({"tag_name":"0.21.1"})") == QStringLiteral("0.21.1"), "respuesta: etiqueta sin v");
    check(version("<html>rate limit</html>").isEmpty(), "respuesta: no es JSON, nada");
    check(version(R"({"message":"Not Found"})").isEmpty(), "respuesta: sin etiqueta, nada");
    check(version(R"({"tag_name":"nightly"})").isEmpty(), "respuesta: etiqueta que no es version, nada");
    check(version(R"({"tag_name":"v1.0<script>"})").isEmpty(), "respuesta: etiqueta con mas cosas, nada");
    const auto notes = updates::latestRelease(R"({"tag_name":"v0.20.0","body":"## Novedades\n- Max hold"})",
                                              QStringLiteral("-linux-x64.tar.gz"));
    check(notes && notes->notes == QStringLiteral("## Novedades\n- Max hold"), "respuesta: las novedades");
    const QByteArray huge = "{\"tag_name\":\"v0.20.0\",\"body\":\"" + QByteArray(100000, 'x') + "\"}";
    const auto cut = updates::latestRelease(huge, QStringLiteral("-linux-x64.tar.gz"));
    check(cut && cut->notes.size() == updates::kMaxNotes, "respuesta: novedades enormes, recortadas");
}

// El paquete de este sistema, para actualizarse sola: de la release de este repo y con su SHA-256 (GitHub lo da)
void assets() {
    const QString sha(64, QLatin1Char('a'));
    const QString base = QStringLiteral("https://github.com/Pwn3dP4nd4/FPV-PitScope/releases/download/v0.20.0/");
    const auto json = [&](const QString &url, const QString &digest) {
        return QStringLiteral(R"({"tag_name":"v0.20.0","assets":[
            {"name":"FPV-PitScope-v0.20.0-windows-x64.zip",
             "browser_download_url":"%1FPV-PitScope-v0.20.0-windows-x64.zip", "digest":"sha256:%3"},
            {"name":"FPV-PitScope-v0.20.0-linux-x64.tar.gz","browser_download_url":"%2","digest":"%4"}]})")
            .arg(base, url, sha, digest).toUtf8();
    };
    const QString linuxPkg = base + QStringLiteral("FPV-PitScope-v0.20.0-linux-x64.tar.gz");
    const auto good = updates::latestRelease(json(linuxPkg, QStringLiteral("sha256:") + sha),
                                             QStringLiteral("-linux-x64.tar.gz"));
    check(good && good->asset == QUrl(linuxPkg) && good->sha256 == QByteArray::fromHex(sha.toLatin1()),
          "paquete: el de este sistema, con su SHA-256");
    const auto win = updates::latestRelease(json(linuxPkg, QString()), QStringLiteral("-windows-x64.zip"));
    check(win && win->asset.toString().endsWith(QStringLiteral("windows-x64.zip")), "paquete: el de Windows");
    const auto noHash = updates::latestRelease(json(linuxPkg, QString()), QStringLiteral("-linux-x64.tar.gz"));
    check(noHash && noHash->version == QStringLiteral("0.20.0") && noHash->asset.isEmpty(),
          "paquete: sin SHA-256, la version pero sin paquete");
    const auto badHash = updates::latestRelease(json(linuxPkg, QStringLiteral("sha256:1234")),
                                                QStringLiteral("-linux-x64.tar.gz"));
    check(badHash && badHash->asset.isEmpty(), "paquete: SHA-256 mal formado, sin paquete");
    const QString digest = QStringLiteral("sha256:") + sha;
    const auto foreign = updates::latestRelease(
        json(QStringLiteral("https://example.com/FPV-PitScope-v0.20.0-linux-x64.tar.gz"), digest),
        QStringLiteral("-linux-x64.tar.gz"));
    check(foreign && foreign->asset.isEmpty(), "paquete: de otra web, sin paquete");
    const QString plain = QString(linuxPkg).replace(QStringLiteral("https:"), QStringLiteral("http:"));
    const auto http = updates::latestRelease(json(plain, digest), QStringLiteral("-linux-x64.tar.gz"));
    check(http && http->asset.isEmpty(), "paquete: sin https, sin paquete");
    const QString mine = updates::assetSuffix();
    check(mine.endsWith(QStringLiteral(".zip")) || mine.endsWith(QStringLiteral(".tar.gz")),
          "paquete: el de este sistema es un zip o un tar.gz");
}

void comparing() {
    check(updates::isNewer(QStringLiteral("0.20.0"), QStringLiteral("0.19.0")), "0.20.0 es mas nueva que 0.19.0");
    check(updates::isNewer(QStringLiteral("0.19.1"), QStringLiteral("0.19.0")), "0.19.1 es mas nueva que 0.19.0");
    check(updates::isNewer(QStringLiteral("1.0.0"), QStringLiteral("0.19.0")), "1.0.0 es mas nueva que 0.19.0");
    check(updates::isNewer(QStringLiteral("0.100.0"), QStringLiteral("0.99.0")), "por numeros, no por letras");
    check(!updates::isNewer(QStringLiteral("0.19.0"), QStringLiteral("0.19.0")), "la misma: no");
    check(!updates::isNewer(QStringLiteral("0.18.2"), QStringLiteral("0.19.0")), "una vieja: no");
}

// Pregunta a una URL (aqui, un fichero) y dice lo que hay; asincrono: espera a la senal hasta 2 s
QStringList ask(const QByteArray &answer, const QString &current) {
    QTemporaryDir dir;
    QFile f(dir.filePath(QStringLiteral("latest.json")));
    if (!f.open(QIODevice::WriteOnly)) return {QStringLiteral("no se puede escribir")};
    f.write(answer);
    f.close();
    updates::Checker c(current, QUrl::fromLocalFile(f.fileName()));
    QStringList said;
    QObject::connect(&c, &updates::Checker::available, [&said](const updates::Release &r) { said << r.version; });
    QSignalSpy spy(&c, &updates::Checker::available);
    c.start();
    spy.wait(2000);
    return said;
}

void checker() {
    check(ask(R"({"tag_name":"v0.20.0"})", QStringLiteral("0.19.0")) == QStringList{QStringLiteral("0.20.0")},
          "comprobador: hay una mas nueva, la dice");

    check(ask(R"({"tag_name":"v0.19.0"})", QStringLiteral("0.19.0")).isEmpty(), "comprobador: la misma, nada");
    check(ask("no json", QStringLiteral("0.19.0")).isEmpty(), "comprobador: respuesta rota, nada");

    // por HTTP, como la de verdad (un fichero llega de una vez, cuando ya no hay nada que cortar)
    FakeRotorHazard server;
    const auto over = [&server](qsizetype padding) {
        server.body = R"({"tag_name":"v0.20.0"})" + QByteArray(padding, ' ');
        updates::Checker c(QStringLiteral("0.19.0"), QUrl(QStringLiteral("http://") + server.address()));
        QSignalSpy spy(&c, &updates::Checker::available);
        c.start();
        spy.wait(3000);
        return spy.size();
    };
    check(over(1024) == 1 && server.requests == 1, "comprobador por HTTP: la dice");
    check(over(5 * 1024 * 1024) == 0 && server.requests == 2, "comprobador por HTTP: una respuesta enorme se corta");
    server.sayLength = false;
    check(over(1024) == 1, "comprobador por HTTP, sin decir su tamano: la dice");
    check(over(5 * 1024 * 1024) == 0, "comprobador por HTTP, sin decir su tamano: una enorme se corta");
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    qRegisterMetaType<updates::Release>();
    reading();
    assets();
    comparing();
    checker();
    std::printf("\n%s\n", failures ? "FALLAN algunos casos" : "OK");
    return failures ? 1 : 0;
}
