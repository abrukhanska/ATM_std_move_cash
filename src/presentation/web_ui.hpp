#ifndef ATM_PRESENTATION_WEB_UI_HPP
#define ATM_PRESENTATION_WEB_UI_HPP

#include "presentation/user_interface.hpp"
#include "presentation/receipt_printer.hpp"

#include <memory>
#include <string>
#include <vector>

namespace atm::presentation {

    class WebUi final : public IUserInterface,
        public IReceiptPrinter {
    public:

        explicit WebUi(
            const std::string& uiPath,
            int port = 8080
        );

        ~WebUi() noexcept override;

        WebUi(const WebUi&) = delete;
        WebUi& operator=(const WebUi&) = delete;

        void showScreen(
            const std::string& title,
            const std::vector<std::string>& lines
        ) override;

        void showError(
            const std::string& message
        ) override;

        Reply prompt(
            const std::string& message
        ) override;

        Reply promptSecret(
            const std::string& message
        ) override;

        Reply choose(
            const std::string& title,
            const std::vector<std::string>& options
        ) override;

        Nav confirm(
            const std::string& message
        ) override;

        // Web receipt printer
        void print(
            const domain::JournalEntry& entry
        ) override;

    private:

        struct Impl;
        std::unique_ptr<Impl> impl_;

    };

} // namespace atm::presentation

#endif // ATM_PRESENTATION_WEB_UI_HPP
