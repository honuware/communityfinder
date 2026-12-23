// PL5 3.2 — what honuware brings that CommunityFinder hasn't set up, at the
// settings a new database is seeded with: no payments and no Google or
// Microsoft sign-in. And the web manifest, which takes its name from the site's
// own settings.

#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "business_logic/app_secret_values.h"
#include "business_logic/auth/server_config.h"
#include "endpoints/endpoint_test_helper.h"
#include "endpoints/web_app.h"
#include "test/src/util/database_test_helper.h"
#include "util/json_value.h"
#include "util/secrets/secret_keys.h"
#include "util/secrets/secret_values.h"
#include "util/secrets/secrets_helper_test_util.h"
#include "util/thread_pool.h"

namespace Endpoints {
namespace {

class ServerConfigScope {
public:
    ServerConfigScope() {
        Auth::ServerConfig::Shutdown();
        Auth::ServerConfig::InitializeTestMode();
    }
    ~ServerConfigScope() { Auth::ServerConfig::Shutdown(); }
};

// Every setting at the value a new database gets.
void UseSeededSettings(EndpointTestHelper& endpointHelper) {
    auto secrets = endpointHelper.GetSecretsHelper();
    auto add = [&](std::string_view key, std::string_view value) {
        secrets->AddSecretTest(std::string(key), std::string(value));
    };
    Secrets::Values::FillInSecretsStringView(add);
    App::FillInAppSecretDefaults(add);
}

Json::Value GetJson(EndpointTestHelper& endpointHelper, const std::string& url) {
    crow::request req;
    req.method = crow::HTTPMethod::Get;
    req.url = url;
    crow::response resp;
    endpointHelper.GetWebApp().GetApp().handle_full(req, resp);
    ThreadPool::GetInstance().Shutdown();
    EXPECT_EQ(resp.code, 200) << url << ": " << resp.body;
    return Json::Value::FromText(resp.body);
}

std::string StringOf(const Json::Value& object, const std::string& key) {
    const Json::Value* value = nullptr;
    if (!object.HasChild(key, &value) || !value->Is<std::string>()) {
        return "<missing>";
    }
    return value->Get<std::string>();
}

TEST(FrameworkDefaultsTest, NoProviderSignInIsOffered) {
    ServerConfigScope serverConfig;
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DefaultsProviders", [&](Transaction& transaction) {
        EndpointTestHelper endpointHelper(transaction, testDb);
        UseSeededSettings(endpointHelper);
        const Json::Value answer = GetJson(endpointHelper, "/api/external_sign_in/providers");
        const Json::Value* providers = nullptr;
        ASSERT_TRUE(answer.HasChild("providers", &providers));
        EXPECT_TRUE(providers->GetArray().empty());
    });
}

// The answer names a processor, but with no key in it nothing can take a card.
TEST(FrameworkDefaultsTest, ThePaymentConfigHasNoKeys) {
    ServerConfigScope serverConfig;
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DefaultsPayments", [&](Transaction& transaction) {
        EndpointTestHelper endpointHelper(transaction, testDb);
        UseSeededSettings(endpointHelper);
        const Json::Value config = GetJson(endpointHelper, "/api/payment_config");
        EXPECT_EQ(StringOf(config, "processor"), "square");
        EXPECT_EQ(StringOf(config, "application_id"), "");
        EXPECT_EQ(StringOf(config, "location_id"), "");
    });
}

TEST(FrameworkDefaultsTest, TheManifestTakesItsNameFromTheSitesSettings) {
    ServerConfigScope serverConfig;
    TestDatabaseUtil testDb;
    testDb.RunInTransaction("DefaultsManifest", [&](Transaction& transaction) {
        EndpointTestHelper endpointHelper(transaction, testDb);
        UseSeededSettings(endpointHelper);
        EXPECT_EQ(StringOf(GetJson(endpointHelper, "/manifest.webmanifest"), "name"),
                  "CommunityFinder");
    });
    testDb.RunInTransaction("DefaultsManifestRenamed", [&](Transaction& transaction) {
        EndpointTestHelper endpointHelper(transaction, testDb);
        UseSeededSettings(endpointHelper);
        endpointHelper.GetSecretsHelper()->AddSecretTest(
            std::string(Secrets::kMailSenderName), "Ballard Finder");
        EXPECT_EQ(StringOf(GetJson(endpointHelper, "/manifest.webmanifest"), "name"),
                  "Ballard Finder");
    });
}

}  // namespace
}  // namespace Endpoints
