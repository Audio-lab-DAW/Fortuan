// Fortuan Native: Settings > Account (Ilja's picks, 31 Dec 2026): sign-in lives on this page, no window of its own. While a
// mail is on its way: what to do, and the field for the code. Planned until its server is online (core/ui/soon.h).
#pragma once
#include "account/client.h"
#include "core/ui/widgets.h"

namespace fn::account {

class Page : public ui::View {
 public:
  explicit Page(std::shared_ptr<Client> c);  // shared: the Settings window may outlive the app's own hold
  ~Page() override;
  void wake(double now) override;
  std::string describe() const override { return "Account"; }

 private:
  void build();
  std::shared_ptr<Client> fHold;
  Client& fC;
  ui::TextField *fMail = nullptr, *fCode = nullptr;
  std::string fTyped, fSentCode;
  int fId = 0;
};

}  // namespace fn::account
