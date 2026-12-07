#pragma once

#include "command_registry.h"

namespace TestHelper {

// CM1 §6 — local data for the feedback loops, each through the same helper
// the site uses, so every check applies:
//   create-report (cr)   a report or tip, signed out or as a person;
//   list-reports (lr)    the curators' queue, by status;
//   resolve-report (rr)  resolve or dismiss one (needs a login);
//   create-claim (cc)    a person claims a listing;
//   review-claim (rc)    approve, reject or revoke a claim (needs a login);
//   set-email-pace (ep)  how often a queue worker hears about new items.
// The queue commands act as someone who works every domain, as an admin does.
void RegisterFeedbackCommands(CommandRegistry& registry);

}  // namespace TestHelper
