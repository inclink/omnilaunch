// core/UpdateSource against the real service with a made-up GitHub (test.sh).
#include "core/UpdateSource.hpp"
#include <curl/curl.h>
#include <cstdio>
#include <cstdlib>
using namespace updates;
using S = Latest::State;
static int bad = 0;
static void check(bool ok, const char* what) { if (!ok) ++bad; std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); }
static std::size_t take(char* p, std::size_t a, std::size_t n, void* to) { static_cast<std::string*>(to)->append(p, a * n); return a * n; }
int main(int, char** v) {
    const std::string server = v[1], card = v[2];
    int open = 210, leaks = 0, asked = 0; // the public repository: its build, 0 if it is gone
    const Get get = [&](const std::string& url, const std::vector<std::string>& headers) {
        Reply r;
        if (url.rfind("https://old", 0) == 0) {
            ++asked;
            for (const auto& h : headers) leaks += h.rfind("X-Prisma-Code", 0) == 0;
            r.status = open ? 200 : 404;
            if (open) r.body = "{\"tag_name\":\"b" + std::to_string(open) + "\",\"name\":\"Prisma HOME 5.7.4\",\"assets\":[{\"name\":\"OmniLaunch.zip\",\"size\":5,\"digest\":\"sha256:" + std::string(64, 'A') + "\",\"browser_download_url\":\"https://old/z\"}]}";
            return r;
        }
        CURL* c = curl_easy_init(); curl_slist* l = nullptr; long status = 0;
        for (const auto& h : headers) l = curl_slist_append(l, h.c_str());
        curl_easy_setopt(c, CURLOPT_URL, url.c_str()); curl_easy_setopt(c, CURLOPT_HTTPHEADER, l); curl_easy_setopt(c, CURLOPT_NOPROXY, "127.0.0.1");
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, take); curl_easy_setopt(c, CURLOPT_WRITEDATA, &r.body);
        if (curl_easy_perform(c) != CURLE_OK) r.error = "net";
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status); r.status = static_cast<int>(status);
        curl_slist_free_all(l); curl_easy_cleanup(c);
        return r;
    };
    const auto ask = [&](const std::string& code, int installed) { return latest(get, code, installed, server, "https://old"); };
    const std::string code = cleanCode(" MI-casa 2027\tAzul \xC3\xB1");
    check(code == "micasa2027azul", "the code as it is typed");
    check(readCode(card).empty(), "no code yet");
    check(writeCode("", card) && readCode(card).empty(), "asked and left for later");
    check(writeCode(code, card) && readCode(card) == code, "the code is kept");
    check(buildOfTag("b301") == 301 && buildOfTag("x") == 0, "the number of a tag");

    check(ask({}, 210).state == S::NeedsCode, "no code, nothing newer in the public one: it asks for it");
    { const auto l = ask({}, 209); check(l.state == S::Found && l.build == 210 && l.sha == std::string(64, 'a'), "no code: the public one still updates it"); }
    asked = 0;
    const auto l = ask(code, 210);
    check(l.state == S::Found && l.build == 301 && l.title == "Prisma HOME 5.8" && l.size == 300000 && asked == 0, "with the code: the private one, and only that");
    { const Reply z = get(l.url, {}); check(z.status == 200 && z.body.size() == l.size, "its download, without the code"); }
    check(ask("micasa2027azuk", 210).state == S::WrongCode, "a wrong code");
    { const Reply r = releases(get, code, server, "https://old"); check(r.status == 200 && r.body.find("b301") != std::string::npos, "the notes"); }
    get(server + "/test-down", {});
    check(ask(code, 210).state == S::Failed, "the service fails: it is said");
    open = 302;
    { const auto r = ask(code, 301); check(r.state == S::Found && r.build == 302, "the service fails: a way out in the public one"); }
    get(server + "/test-up", {});
    open = 0;
    check(ask({}, 210).state == S::NeedsCode, "the public one is gone");
    check(latest([](const auto&, const auto&) { return Reply{0, {}, "offline"}; }, code, 1).state == S::Failed, "offline");
    check(latest([](const auto&, const auto&) { return Reply{200, "[1", {}}; }, code, 1).state == S::Failed, "not JSON");
    check(latest([](const auto&, const auto&) { return Reply{200, "{\"tag_name\":7,\"assets\":[3,{\"name\":1}]}", {}}; }, code, 1).state == S::Failed, "strange JSON");
    check(leaks == 0, "the code never goes to GitHub");
    return bad ? 1 : 0;
}
