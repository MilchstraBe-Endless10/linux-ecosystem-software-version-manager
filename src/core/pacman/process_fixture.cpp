#include <cstdlib>
#include <iostream>
#include <string>
#include <chrono>
#include <thread>

#include <csignal>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {

bool confirm_key(char &key)
{
    std::cout << "\x1b[2J\x1b[HPROCESS_FIXTURE: awaiting confirm key" << std::flush;
    termios original {};
    if (::tcgetattr(STDIN_FILENO, &original) != 0)
        return false;
    termios raw = original;
    raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0)
        return false;
    const ssize_t count = ::read(STDIN_FILENO, &key, 1);
    const int restoreResult = ::tcsetattr(STDIN_FILENO, TCSANOW, &original);
    return count == 1 && restoreResult == 0;
}

} // namespace

// This executable is launched only from isolated tests. It never invokes a
// package manager or performs filesystem/network operations.
int main(int argc, char **argv)
{
    if (argc > 2 || (argc == 2 && std::string(argv[1]) != "-Syu"))
        return 64;
#ifdef COSMOS_PASSWORD_PROMPT_FIXTURE
    std::cout << "Password:" << std::flush;
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    return 12;
#else
    std::cout << "PROCESS_FIXTURE_PID:" << ::getpid() << std::endl;
    if (::isatty(STDIN_FILENO)) {
        const int controllingTerminal = ::open("/dev/tty", O_RDWR | O_CLOEXEC);
        if (controllingTerminal < 0 || !::isatty(controllingTerminal)) {
            if (controllingTerminal >= 0)
                ::close(controllingTerminal);
            std::cout << "PROCESS_FIXTURE_CONTROL_TTY:unavailable" << std::endl;
            return 71;
        }
        ::close(controllingTerminal);
        std::cout << "PROCESS_FIXTURE_CONTROL_TTY:present" << std::endl;

        winsize size {};
        if (::ioctl(STDIN_FILENO, TIOCGWINSZ, &size) == 0)
            std::cout << "PROCESS_FIXTURE_TTY:" << size.ws_row << 'x'
                      << size.ws_col << std::endl;
        else
            std::cout << "PROCESS_FIXTURE_TTY:unavailable" << std::endl;

        for (;;) {
            char key = '\0';
            if (!confirm_key(key))
                return 70;
            if (key == 'n' || key == 'N') {
                std::cout << "\r\nUpdate cancelled" << std::endl;
                std::cout << "PROCESS_FIXTURE: cleanup after cancelled confirmation" << std::endl;
                return 0;
            }
            if (key == 'y' || key == 'Y')
                break;
            std::cout << "\r\nPROCESS_FIXTURE: invalid confirm key; retry" << std::endl;
        }
        std::cout << "\r\nPROCESS_FIXTURE: confirmation accepted" << std::endl;
    }

    std::cout << "PROCESS_FIXTURE: awaiting input" << std::endl;
    std::cerr << "https://alice:secret@example.invalid/repo?token=fixture-secret" << std::endl;
    if (std::getenv("COSMOS_UNTRUSTED_TEST_ENV") != nullptr)
        std::cerr << "FIXTURE_ENV_LEAKED" << std::endl;

    bool echoMode = false;
    std::string input;
    while (std::getline(std::cin, input)) {
        if (input == "echo") {
            echoMode = true;
            std::cout << "PROCESS_FIXTURE: echo mode enabled" << std::endl;
            continue;
        }
        if (input == "invalid") {
            std::cout << "PROCESS_FIXTURE: invalid input; retry" << std::endl;
            continue;
        }
        if (input == "stage-one") {
            std::cout << "PROCESS_FIXTURE: awaiting second stage" << std::endl;
            continue;
        }
        if (input == "continue") {
            std::cout << "PROCESS_FIXTURE: completed" << std::endl;
            return 0;
        }
        if (input == "cancel") {
            std::cout << "Update cancelled" << std::endl;
            std::cout << "PROCESS_FIXTURE: cleanup after cancelled confirmation" << std::endl;
            return 0;
        }
        if (input == "fail") {
            std::cerr << "PROCESS_FIXTURE: operation failed" << std::endl;
            return 7;
        }
        if (input == "crash") {
            std::raise(SIGTERM);
            return 12;
        }
        if (echoMode) {
            std::cout << "PROCESS_FIXTURE_ECHO:" << input << std::endl;
            continue;
        }
        std::cerr << "PROCESS_FIXTURE: unexpected input" << std::endl;
        return 2;
    }
    std::cerr << "PROCESS_FIXTURE: input stream closed" << std::endl;
    return 11;
#endif
}
