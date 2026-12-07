#pragma once

#include <string>
#include <string_view>

#include "util/mail/mail_helper.h"

class Transaction;

namespace Secrets {
class SecretsHelper;
}

namespace Feedback {

// One email from the site's address, as CM1's emails all go: the claimant's
// decision, the "we looked" note, and the workers' new-item emails. Returns ""
// when it went, else what went wrong (logged by the caller, who knows what it
// was for). `bodyHtml` must already be NormalizeCrLf'd.
std::string SendFeedbackEmail(
    Transaction& transaction,
    Secrets::SecretsHelper& secrets,
    const ::Mail::MailHelperPtr& mailHelper,
    const ::Mail::MailAddress& to,
    std::string_view subject,
    std::string_view bodyHtml);

// The site's name and its address with no trailing slash, for the emails'
// links ("https://example.org" + "/guide/orgs/x").
struct SiteBranding {
    std::string name;
    std::string url;
};
SiteBranding LoadSiteBranding(Transaction& transaction, Secrets::SecretsHelper& secrets);

}  // namespace Feedback
