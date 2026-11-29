const screen = document.getElementById("screen-content");
const cards = document.querySelectorAll(".bank-card");
const keys = document.querySelectorAll(".key");
const sessionText = document.getElementById("session-text");
const insertedCard = document.querySelector(".inserted-card");

let state = null;
let lastRevision = -1;
let sending = false;
let polling = false;



const printedReceipt =
    document.getElementById("printed-receipt");

const receiptContent =
    document.getElementById("receipt-content");

let lastReceiptRevision = 0;
let pendingReceipt = [];

const dispensedCash =
    document.getElementById("dispensed-cash");

const cashStatus =
    document.getElementById("cash-status");

let withdrawalDisplayed = false;
let cashTimer = null;

// ==============================
// COMMUNICATION WITH C++
// ==============================

// Get current ATM state.

async function updateState() {

    if (polling || sending) return;

    polling = true;

    try {

        const response = await fetch("/api/state", {
            cache: "no-store"
        });

        if (!response.ok) {
            throw new Error("Server unavailable");
        }

        const newState = await response.json();

        if (sending) return;

        if (newState.revision !== lastRevision) {

            state = newState;
            lastRevision = newState.revision;

            document.body.classList.remove("atm-offline");

            document.querySelector(".status").innerHTML =
                '<span class="status-dot"></span> In service';

            document.querySelector(".info-status").innerHTML =
                '<span class="status-dot"></span> ATM operational';

            renderScreen();
            updateReceipt();
            updateCashDispenser();

        }

    } catch (error) {

        sessionText.textContent = "Disconnected from C++";
        lastRevision = -1;
        state = null;

        document.body.classList.add("atm-offline");

        document.querySelector(".status").innerHTML =
            '<span class="status-dot"></span> Offline';

        document.querySelector(".info-status").innerHTML =
            '<span class="status-dot"></span> ATM unavailable';

        screen.replaceChildren();

        addElement("h2", "ATM UNAVAILABLE");
        addElement("p", "Connection to the ATM server has been lost.");
        addElement("p", "Please contact technical support.");

        resetCardSelection();

    } finally {

        polling = false;

    }

}


// Send user response to C++.

async function sendReply(action, extra = {}) {

    if (!state || !state.waiting || sending) return;

    sending = true;

    const data = new URLSearchParams({
        revision: String(state.revision),
        action: action,
        ...extra
    });

    try {

        const response = await fetch("/api/reply", {

            method: "POST",

            headers: {
                "Content-Type":
                    "application/x-www-form-urlencoded",

                "X-ATM-UI": "1"
            },

            body: data

        });

        if (!response.ok) {

            showLocalError(
                "Response rejected. Please try again."
            );

        } else {

            state.waiting = false;

            sessionText.textContent = "Processing...";

        }

    } catch (error) {

        showLocalError("Cannot connect to ATM server.");

    } finally {

        sending = false;

        updateState();

    }

}


// ==============================
// SCREEN ELEMENTS
// ==============================

function addElement(tag, text, className = "") {

    const element = document.createElement(tag);

    element.textContent = text;
    element.className = className;

    screen.appendChild(element);

    return element;

}


function addButton(text, className, action) {

    const button = addElement(
        "button",
        text,
        className
    );

    button.addEventListener("click", action);

    return button;

}


function showLocalError(message) {

    const error = document.getElementById("error-message");

    if (error) {
        error.textContent = message;
    }

}


function addError() {

    const error = addElement(
        "div",
        state.error || ""
    );

    error.id = "error-message";

}


// ==============================
// RENDER ATM SCREEN
// ==============================

function renderScreen() {

    screen.replaceChildren();

    const cardPrompt = isCardPrompt();

    if (cardPrompt) {

        resetCardSelection();
        resetReceiptDisplay();

        lastReceiptRevision = state.receiptRevision;
    }

    // Screen title

    addElement(
        "h2",
        state.title || "ATM TERMINAL"
    );


    // Information received from C++

    state.lines.forEach(line => {

        if (line.startsWith("Balance:")) {

            addElement(
                "p",
                "AVAILABLE BALANCE",
                "balance-label"
            );

            addElement(
                "p",
                line.replace("Balance:", "").trim() + " UAH",
                "balance-value"
            );

        } else {

            let displayLine = line;

            if (line.startsWith("Amount:") &&
                !line.includes("UAH")) {

                displayLine += " UAH";

            }

            addElement("p", displayLine, "screen-line");

        }

    });


    // Current request

    if (state.message) {

        const className = state.mode === "choose"
            ? "menu-label"
            : "screen-question";

        addElement("p", state.message, className);

    }


    // Display only information

    if (!state.waiting) {

        addError();

        sessionText.textContent = "Processing...";

        return;

    }


    // Choose the correct screen type.

    switch (state.mode) {

        case "prompt":
            renderInput(false);
            break;

        case "secret":
            renderInput(true);
            break;

        case "choose":
            renderMenu();
            break;

        case "confirm":
            renderConfirmation();
            break;

        default:
            addError();
            break;

    }

}


// ==============================
// INPUT SCREEN
// ==============================

function renderInput(secret) {

    const input = document.createElement("input");

    input.id = "atm-input";

    input.type = secret ? "password" : "text";

    input.autocomplete = "off";

    if (isCardPrompt()) {

        input.placeholder = "0000 0000 0000 0000";
        input.maxLength = 16;
        input.inputMode = "numeric";

        sessionText.textContent = "Waiting for card";

    } else if (secret) {

        input.placeholder = "Enter PIN";
        input.inputMode = "numeric";

        sessionText.textContent = "Secure input";

    } else {

        input.placeholder = "Enter value";

        sessionText.textContent = "Waiting for input";

    }

    input.addEventListener("keydown", event => {

        if (event.key === "Enter") {
            submitInput();
        }

    });

    input.addEventListener("input", () => {

        if (isCardPrompt()) {

            input.value = input.value
                .replace(/\D/g, "")
                .slice(0, 16);

            resetCardSelection();

        }

    });

    screen.appendChild(input);

    addError();

    addButton(
        "Continue",
        "primary-button",
        submitInput
    );

    addButton(
        "Cancel",
        "secondary-button",
        () => sendReply("cancel")
    );

    input.focus();

}


function submitInput() {

    const input = document.getElementById("atm-input");

    if (!input) return;

    if (!input.value.trim()) {

        showLocalError("Input cannot be empty.");

        return;

    }

    if (isCardPrompt() && !/^\d{16}$/.test(input.value)) {

        showLocalError("Enter a valid 16-digit card number.");

        return;

    }

    sendReply("submit", {
        text: input.value
    });

}


// ==============================
// MENU SCREEN
// ==============================

function renderMenu() {

    sessionText.textContent = "Select an operation";

    addError();

    state.options.forEach((option, index) => {

        addButton(
            option,
            "primary-button menu-button",
            () => sendReply("choose", {
                index: String(index)
            })
        );

    });

    addButton(
        "Cancel",
        "secondary-button",
        () => sendReply("cancel")
    );

}


// ==============================
// CONFIRMATION SCREEN
// ==============================

function renderConfirmation() {

    sessionText.textContent = "Waiting for confirmation";

    addError();

    addButton(
        "Yes",
        "primary-button",
        () => sendReply("confirm")
    );

    addButton(
        "No",
        "secondary-button",
        () => sendReply("cancel")
    );

}


// ==============================
// BANK CARDS
// ==============================

function isCardPrompt() {

    if (!state || state.mode !== "prompt") {
        return false;
    }

    const message = state.message.toLowerCase();

    return message.includes("card") &&
        !message.includes("recipient") &&
        !message.includes("destination") &&
        !message.includes("target");

}


function resetCardSelection() {

    cards.forEach(card => {
        card.classList.remove("selected");
    });

    insertedCard.classList.remove("visible");

}


cards.forEach(card => {

    card.addEventListener("click", () => {

        if (!isCardPrompt() ||
            !state.waiting ||
            sending) return;

        const input = document.getElementById("atm-input");

        if (!input) return;

        resetCardSelection();

        card.classList.add("selected");

        input.value = card.dataset.number;

        insertedCard.classList.add("visible");

        insertedCard.style.background =
            getComputedStyle(card).backgroundImage;

        sessionText.textContent = "Card selected";

        showLocalError("");

    });

});


// ==============================
// PHYSICAL KEYPAD
// ==============================

keys.forEach(key => {

    key.addEventListener("click", () => {

        if (!state || !state.waiting || sending) return;

        const value = key.textContent.trim();

        const input = document.getElementById("atm-input");

        if (value === "CANCEL") {

            sendReply("cancel");

            return;

        }

        if (value === "ENTER") {

            if (state.mode === "confirm") {

                sendReply("confirm");

            } else {

                submitInput();

            }

            return;

        }

        if (!input) return;

        if (value === "CLEAR") {

            input.value = "";

        } else if (value === "←") {

            input.value = input.value.slice(0, -1);

        } else if (/^\d+$/.test(value)) {

            input.value += value;

            if (input.maxLength > 0) {

                input.value = input.value.slice(
                    0,
                    input.maxLength
                );

            }

        }

        if (isCardPrompt()) {
            resetCardSelection();
        }

        showLocalError("");

    });

});


// ==============================
// START COMMUNICATION
// ==============================

sessionText.textContent = "Connecting to ATM...";

updateState();

setInterval(updateState, 250);


// ==============================
// RECEIPT PRINTER
// ==============================


function resetReceiptDisplay() {

    pendingReceipt = [];
    printedReceipt.hidden = true;

    receiptContent.className = "receipt-placeholder";

    receiptContent.innerHTML = `
        <div class="paper-icon">
            <span></span>
            <span></span>
            <span></span>
            <span></span>
        </div>

        <strong>No receipt yet</strong>

        <p>Your transaction receipt will appear here.</p>
    `;
}
function updateReceipt() {

    if (!state || !state.receipt) return;

    if (state.receiptRevision === lastReceiptRevision) {
        return;
    }

    lastReceiptRevision = state.receiptRevision;

    pendingReceipt = [...state.receipt];

    printedReceipt.hidden = pendingReceipt.length === 0;

}


printedReceipt.addEventListener("click", () => {

    if (pendingReceipt.length === 0) return;

    printedReceipt.hidden = true;

    receiptContent.replaceChildren();

    receiptContent.className = "receipt-paper";
    const closeButton = document.createElement("button");

    closeButton.className = "receipt-close";
    closeButton.textContent = "×";
    closeButton.title = "Close receipt";

    closeButton.addEventListener("click", resetReceiptDisplay);

    receiptContent.appendChild(closeButton);


    function addReceiptElement(tag, text, className = "") {

        const element = document.createElement(tag);

        element.textContent = text;
        element.className = className;

        receiptContent.appendChild(element);

        return element;
    }


    addReceiptElement("h3", "std::move(cash)");

    addReceiptElement(
        "p",
        "ATM-001 | TRANSACTION RECEIPT",
        "receipt-subtitle"
    );

    receiptContent.appendChild(
        document.createElement("hr")
    );


    pendingReceipt.forEach(line => {

        const className = line.startsWith("Amount:")
            ? "receipt-amount"
            : "receipt-line";

        addReceiptElement("p", line, className);

    });


    receiptContent.appendChild(
        document.createElement("hr")
    );

    addReceiptElement(
        "p",
        "Thank you for using our ATM!",
        "receipt-footer"
    );

    pendingReceipt = [];

});


// ==============================
// CASH DISPENSER
// ==============================

function updateCashDispenser() {

    if (!state) return;

    const successfulWithdrawal =
        state.title === "Withdrawal successful";

    if (!successfulWithdrawal) {

        withdrawalDisplayed = false;
        return;

    }

    if (withdrawalDisplayed) return;

    withdrawalDisplayed = true;

    clearTimeout(cashTimer);

    dispensedCash.hidden = true;

    // Restart the CSS animation.
    void dispensedCash.offsetWidth;

    dispensedCash.hidden = false;

    cashStatus.textContent = "Dispensing cash...";

    cashTimer = setTimeout(() => {

        dispensedCash.hidden = true;

        cashStatus.textContent = "Cash dispensed";

        cashTimer = setTimeout(() => {

            cashStatus.textContent = "";

        }, 2000);

    }, 3000);

}
