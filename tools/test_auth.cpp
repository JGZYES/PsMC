#include "../src/auth.h"
#include "../src/net.h"
#include "../src/json.h"
#include <cstdio>

int wmain() {
    using namespace pmc;
    printf("--- 1. device code ---\n");
    auto dc = msauth::StartDeviceCode(msauth::kDefaultClientId);
    printf("ok=%d code=%s url=%s interval=%d err=%ls\n", (int)dc.ok, dc.userCode.c_str(),
           dc.verificationUri.c_str(), dc.interval, dc.error.c_str());

    printf("--- 2. xbox live with bogus token ---\n");
    McAccount acc;
    std::wstring err;
    bool ok = msauth::ExchangeToMinecraft("bogus_token_value", acc, err);
    printf("ok=%d err=%ls\n", (int)ok, err.c_str());

    printf("--- 3. raw xbl response ---\n");
    std::string body =
        "{\"Properties\":{\"AuthMethod\":\"RPS\",\"SiteName\":\"user.auth.xboxlive.com\","
        "\"RpsTicket\":\"d=bogus\"},\"RelyingParty\":\"http://auth.xboxlive.com\",\"TokenType\":\"JWT\"}";
    HttpResponse r = HttpPost(L"https://user.auth.xboxlive.com/user/authenticate", body,
                              L"application/json", L"x-xbl-contract-version: 1\r\n");
    printf("status=%d ok=%d body=%s\n", r.status, (int)r.ok, r.body.c_str());
    return 0;
}
