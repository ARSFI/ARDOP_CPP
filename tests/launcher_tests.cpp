// The ARDOP_Win.exe launcher's command line (apps/ardop-win-launcher).
#include <doctest/doctest.h>

#include "launcher.hpp"

namespace la = ardop::launcher;

TEST_CASE("launcher: the arguments after the program name, as Winlink Express passes them") {
    CHECK(la::argumentsAfterProgram(R"("C:\RMS Express\ARDOP_Win.exe" TCPIP 8515 127.0.0.1)") == "TCPIP 8515 127.0.0.1");
    CHECK(la::argumentsAfterProgram(R"(C:\RMS\ARDOP_Win.exe   TCPIP 8515 127.0.0.1)") == "TCPIP 8515 127.0.0.1");
    CHECK(la::argumentsAfterProgram(R"("C:\RMS Express\ARDOP_Win.exe")") == "");
    CHECK(la::argumentsAfterProgram("ARDOP_Win") == "");
    CHECK(la::argumentsAfterProgram(R"("unterminated)") == "");
}

TEST_CASE("launcher: arguments quoted as CommandLineToArgvW reads them") {
    CHECK(la::quoteArgument("plain") == "plain");
    CHECK(la::quoteArgument("") == R"("")");
    CHECK(la::quoteArgument(R"(C:\RMS Express)") == R"("C:\RMS Express")");
    // A trailing backslash would escape the closing quote: doubled.
    CHECK(la::quoteArgument(R"(C:\RMS Express\)") == R"("C:\RMS Express\\")");
    CHECK(la::quoteArgument(R"(say "hi")") == R"("say \"hi\"")");
    CHECK(la::quoteArgument(R"(a\"b c)") == R"("a\\\"b c")");
    CHECK(la::quoteArgument(R"(C:\no\spaces\)") == R"(C:\no\spaces\)");  // no quotes: backslashes are literal
}

TEST_CASE("launcher: the program's command line") {
    CHECK(la::programCommandLine(R"(C:\Program Files\ardop-cpp\bin\ardop-gui.exe)", R"(C:\RMS Express 2)",
                                 "TCPIP 8517 127.0.0.1") ==
          R"("C:\Program Files\ardop-cpp\bin\ardop-gui.exe" --data-dir "C:\RMS Express 2" TCPIP 8517 127.0.0.1)");
    CHECK(la::programCommandLine(R"(C:\ardop\ardop-gui.exe)", R"(C:\RMS)", "  ") ==
          R"(C:\ardop\ardop-gui.exe --data-dir C:\RMS)");
}

TEST_CASE("launcher: the target file") {
    CHECK(la::targetFromFile("C:\\ardop-cpp\\bin\\ardop-gui.exe\r\n") == R"(C:\ardop-cpp\bin\ardop-gui.exe)");
    CHECK(la::targetFromFile("\xEF\xBB\xBF\r\n  \"C:\\Program Files\\ardop-cpp\\bin\\ardop-gui.exe\"  \r\nignored\r\n") ==
          R"(C:\Program Files\ardop-cpp\bin\ardop-gui.exe)");
    CHECK(la::targetFromFile("") == "");
    CHECK(la::targetFromFile("\r\n \n") == "");
}
