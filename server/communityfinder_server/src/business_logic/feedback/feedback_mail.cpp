#include "business_logic/feedback/feedback_mail.h"

#include <stdexcept>

#include "business_logic/feedback/feedback_text.h"
#include "util/mail/tenant_branding.h"
#include "util/secrets/secrets_helper.h"

namespace Feedback {

std::string SendFeedbackEmail(
    Transaction& transaction,
    Secrets::SecretsHelper& secrets,
    const ::Mail::MailHelperPtr& mailHelper,
    const ::Mail::MailAddress& to,
    std::string_view subject,
    std::string_view bodyHtml) {
    try {
        if (!mailHelper) {
            throw std::runtime_error("no mail helper");
        }
        ::Mail::MailMessage message(::Mail::LoadSenderAddress(secrets, transaction), to);
        message.SetSubject(OneLine(subject));
        message.SetBodyHtml(std::string(bodyHtml));
        mailHelper->SendMail(message);
        return "";
    }
    catch (const std::exception& e) {
        return e.what();
    }
    catch (...) {
        return "unknown error";
    }
}

SiteBranding LoadSiteBranding(Transaction& transaction, Secrets::SecretsHelper& secrets) {
    const ::Mail::TenantBranding branding = ::Mail::LoadTenantBranding(secrets, transaction);
    SiteBranding site{ branding.studioName, branding.websiteUrl };
    while (!site.url.empty() && site.url.back() == '/') site.url.pop_back();
    return site;
}

}  // namespace Feedback
