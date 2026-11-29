#include "presentation/web_ui.hpp"
#include "domain/enums.hpp"

#include "httplib.h"

#include <mutex>
#include <condition_variable>
#include <thread>
#include <optional>
#include <stdexcept>
#include <iostream>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <utility>

namespace atm::presentation {

    namespace {

        // Convert text into a valid JSON string.
        std::string jsonString(const std::string& text) {

            std::string result = "\"";

            for (unsigned char ch : text) {

                switch (ch) {

                case '"':  result += "\\\""; break;
                case '\\': result += "\\\\"; break;
                case '\n': result += "\\n"; break;
                case '\r': result += "\\r"; break;
                case '\t': result += "\\t"; break;

                default:

                    if (ch < 32) {

                        const char* hex = "0123456789abcdef";

                        result += "\\u00";
                        result += hex[ch >> 4];
                        result += hex[ch & 15];

                    }
                    else {

                        result += static_cast<char>(ch);

                    }
                }
            }

            return result + "\"";
        }


        // Convert a vector of strings into a JSON array.
        std::string jsonArray(
            const std::vector<std::string>& values
        ) {

            std::string result = "[";

            for (std::size_t i = 0; i < values.size(); ++i) {

                if (i != 0) {
                    result += ",";
                }

                result += jsonString(values[i]);
            }

            return result + "]";
        }

    }


    // Internal implementation of WebUi.
    struct WebUi::Impl {

        httplib::Server server;
        std::thread serverThread;

        std::mutex mutex;
        std::condition_variable condition;

        std::string title = "Welcome to ATM";
        std::string message;
        std::string error;
        std::string mode = "screen";

        std::vector<std::string> lines;
        std::vector<std::string> options;

        // Latest transaction receipt.
        std::vector<std::string> receipt;
        std::uint64_t receiptRevision = 0;

        std::optional<Reply> response;

        bool waiting = false;
        bool stopped = false;

        std::uint64_t revision = 0;


        Impl(const std::string& uiPath, int port) {

            // Serve HTML, CSS and JavaScript.
            if (!server.set_mount_point("/", uiPath)) {

                throw std::runtime_error(
                    "Cannot find UI directory: " + uiPath
                );
            }


            // Browser requests the current ATM screen.
            server.Get("/api/state",
                [this](const httplib::Request&,
                    httplib::Response& res) {

                        std::lock_guard lock(mutex);

                        std::string json = "{";

                        json += "\"title\":" + jsonString(title);
                        json += ",\"message\":" + jsonString(message);
                        json += ",\"error\":" + jsonString(error);
                        json += ",\"mode\":" + jsonString(mode);
                        json += ",\"lines\":" + jsonArray(lines);
                        json += ",\"options\":" + jsonArray(options);

                        // Receipt information.
                        json += ",\"receipt\":" + jsonArray(receipt);

                        json += ",\"receiptRevision\":";
                        json += std::to_string(receiptRevision);

                        json += ",\"waiting\":";
                        json += waiting ? "true" : "false";

                        json += ",\"revision\":";
                        json += std::to_string(revision);

                        json += "}";

                        res.set_header(
                            "Cache-Control", "no-store"
                        );

                        res.set_content(
                            json, "application/json"
                        );
                }
            );


            // Browser sends a user response.
            server.Post("/api/reply",
                [this, port](const httplib::Request& req,
                    httplib::Response& res) {

                        const std::string origin =
                            req.get_header_value("Origin");

                        const std::string expectedOrigin =
                            "http://127.0.0.1:" +
                            std::to_string(port);

                        if (origin != expectedOrigin ||
                            req.get_header_value("X-ATM-UI") != "1") {

                            res.status = 403;
                            return;
                        }

                        std::lock_guard lock(mutex);

                        if (!waiting || response.has_value()) {

                            res.status = 409;
                            return;
                        }

                        if (!req.has_param("revision") ||
                            req.get_param_value("revision") !=
                            std::to_string(revision)) {

                            res.status = 409;
                            return;
                        }

                        const std::string action =
                            req.get_param_value("action");

                        Reply reply{
                            Nav::Ok,
                            "",
                            std::nullopt
                        };

                        if (action == "cancel") {

                            reply.nav = Nav::Cancel;
                        }

                        else if (action == "exit") {

                            reply.nav = Nav::Exit;
                        }

                        else if (action == "submit" &&
                            (mode == "prompt" ||
                                mode == "secret")) {

                            reply.text =
                                req.get_param_value("text");

                            if (reply.text.find_first_not_of(
                                " \t\r\n"
                            ) == std::string::npos) {

                                res.status = 400;
                                return;
                            }
                        }

                        else if (action == "choose" &&
                            mode == "choose") {

                            try {

                                const std::string value =
                                    req.get_param_value("index");

                                std::size_t pos = 0;

                                const auto index =
                                    std::stoull(value, &pos);

                                if (pos != value.size() ||
                                    index >= options.size()) {

                                    res.status = 400;
                                    return;
                                }

                                reply.index =
                                    static_cast<std::size_t>(index);

                            }
                            catch (const std::invalid_argument&) {

                                res.status = 400;
                                return;

                            }
                            catch (const std::out_of_range&) {

                                res.status = 400;
                                return;

                            }
                        }

                        else if (action == "confirm" &&
                            mode == "confirm") {

                            reply.nav = Nav::Ok;
                        }

                        else {

                            res.status = 400;
                            return;
                        }

                        // Prepare the HTTP response before
                        // publishing the user's reply.
                        res.set_content(
                            "OK",
                            "text/plain"
                        );

                        response = std::move(reply);

                        waiting = false;

                        ++revision;

                        condition.notify_one();
                }
            );


            // Listen only on the local computer.
            if (!server.bind_to_port("127.0.0.1", port)) {

                throw std::runtime_error(
                    "Cannot start local ATM server."
                );
            }


            // Run HTTP server in a separate thread.
            serverThread = std::thread([this]() {

                try {

                    server.listen_after_bind();

                }
                catch (...) {

                    // Prevent an exception from escaping
                    // the server thread.
                    server.stop();

                }

                {
                    std::lock_guard lock(mutex);

                    stopped = true;
                    waiting = false;

                    ++revision;
                }

                condition.notify_all();
                });


            // If initialization fails after starting the
            // thread, stop and join it before rethrowing.
            try {

                server.wait_until_ready();

                {
                    std::lock_guard lock(mutex);

                    if (stopped) {

                        throw std::runtime_error(
                            "ATM server stopped during startup."
                        );
                    }
                }

                std::cout
                    << "ATM Web UI: http://127.0.0.1:"
                    << port << '\n';

            }
            catch (...) {

                server.stop();

                if (serverThread.joinable()) {

                    serverThread.join();
                }

                throw;
            }
        }


        // Stop server and release resources.
        ~Impl() noexcept {

            server.stop();

            if (serverThread.joinable()) {

                serverThread.join();
            }
        }


        // Wait for an answer from the browser.
        Reply waitForReply(
            const std::string& newMode,
            const std::string& newMessage,
            const std::vector<std::string>& newOptions = {}
        ) {

            // Prepare the request before modifying
            // the shared state.
            std::string preparedMode = newMode;
            std::string preparedMessage = newMessage;

            std::vector<std::string> preparedOptions =
                newOptions;

            std::unique_lock lock(mutex);

            if (stopped) {

                return { Nav::Exit, "", std::nullopt };
            }

            // Publish the prepared request.
            mode.swap(preparedMode);
            message.swap(preparedMessage);
            options.swap(preparedOptions);

            response.reset();

            waiting = true;

            ++revision;

            try {

                condition.wait(lock, [this]() {

                    return response.has_value() || stopped;
                    });

            }
            catch (...) {

                waiting = false;

                response.reset();

                ++revision;

                throw;
            }

            if (!response.has_value()) {

                return { Nav::Exit, "", std::nullopt };
            }

            Reply result = std::move(*response);

            response.reset();

            error.clear();

            title.clear();
            lines.clear();
            message.clear();
            options.clear();

            return result;
        }

    };


    // Constructor
    WebUi::WebUi(
        const std::string& uiPath,
        int port
    )
        : impl_(std::make_unique<Impl>(uiPath, port)) {
    }


    // Destructor
    WebUi::~WebUi() noexcept = default;


    // Display information.
    void WebUi::showScreen(
        const std::string& title,
        const std::vector<std::string>& lines
    ) {

        // Prepare the complete screen before modifying
        // the shared state.
        std::string preparedTitle = title;

        std::vector<std::string> preparedLines = lines;

        std::string preparedMode = "screen";

        std::lock_guard lock(impl_->mutex);

        impl_->title.swap(preparedTitle);
        impl_->lines.swap(preparedLines);
        impl_->mode.swap(preparedMode);

        impl_->message.clear();
        impl_->options.clear();

        // Keep errors until the next user response.
        // This prevents retained-card errors from disappearing.

        ++impl_->revision;
    }


    // Display an error.
    void WebUi::showError(
        const std::string& message
    ) {

        std::string preparedError = message;

        std::lock_guard lock(impl_->mutex);

        impl_->error.swap(preparedError);

        ++impl_->revision;
    }


    // Request ordinary input.
    Reply WebUi::prompt(
        const std::string& message
    ) {

        return impl_->waitForReply(
            "prompt",
            message
        );
    }


    // Request hidden input, for example PIN.
    Reply WebUi::promptSecret(
        const std::string& message
    ) {

        return impl_->waitForReply(
            "secret",
            message
        );
    }


    // Display a menu.
    Reply WebUi::choose(
        const std::string& title,
        const std::vector<std::string>& options
    ) {

        return impl_->waitForReply(
            "choose",
            title,
            options
        );
    }


    // Request confirmation.
    Nav WebUi::confirm(
        const std::string& message
    ) {

        return impl_->waitForReply(
            "confirm",
            message
        ).nav;
    }


    // ==============================
    // WEB RECEIPT PRINTER
    // ==============================

    void WebUi::print(
        const domain::JournalEntry& entry
    ) {

        std::vector<std::string> receiptLines;

        receiptLines.push_back(
            "Transaction ID: " +
            std::to_string(entry.id)
        );

        receiptLines.push_back(
            "Date: " + entry.localDay
        );


        // Transaction time.
        const std::time_t timestamp =
            static_cast<std::time_t>(entry.atUtc);

        std::tm local{};

#ifdef _WIN32

        const bool timeValid =
            (localtime_s(&local, &timestamp) == 0);

#else

        const bool timeValid =
            (localtime_r(&timestamp, &local) != nullptr);

#endif

        if (timeValid) {

            std::ostringstream timeStream;

            timeStream << std::put_time(
                &local, "%H:%M:%S"
            );

            receiptLines.push_back(
                "Time: " + timeStream.str()
            );
        }


        // Operation details.
        receiptLines.push_back(
            "Operation: " +
            std::string(domain::toString(entry.kind))
        );

        receiptLines.push_back(
            "Card: " + entry.actor.masked()
        );

        receiptLines.push_back(
            "Amount: " + entry.amount.format() + " UAH"
        );


        // Banknotes.
        if (entry.kind == domain::EntryKind::Withdrawal ||
            entry.kind == domain::EntryKind::Deposit ||
            entry.kind == domain::EntryKind::CashLoaded ||
            entry.kind == domain::EntryKind::CashUnloaded) {

            for (const auto denomination :
                domain::kAllDenominations) {

                const auto count =
                    entry.cash.count(denomination);

                if (count > 0) {

                    receiptLines.push_back(
                        "Banknotes: " +
                        std::to_string(
                            domain::denominationUah(denomination)
                        ) +
                        " UAH x " +
                        std::to_string(count)
                    );
                }
            }
        }


        // Optional transaction details.
        if (entry.account.has_value()) {

            receiptLines.push_back(
                "Account ID: " +
                std::to_string(*entry.account)
            );
        }

        if (entry.target.has_value()) {

            receiptLines.push_back(
                "Target account: " +
                std::to_string(*entry.target)
            );
        }

        if (entry.subjectCard.has_value()) {

            receiptLines.push_back(
                "Subject card: " +
                entry.subjectCard->masked()
            );
        }


        // Publish the complete receipt to the browser.
        std::lock_guard lock(impl_->mutex);

        impl_->receipt.swap(receiptLines);

        ++impl_->receiptRevision;
        ++impl_->revision;
    }

} // namespace atm::presentation
