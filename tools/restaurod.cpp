// FCP RESTAURO - servizio audio dell'app EDITOR: editor/service/EditService.cpp a righe JSON su stdin/stdout.
// --null-output: nessun dispositivo audio (prove automatiche).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <cstdio>
#include <iostream>
#include <string>

#include "EditService.h"

int main(int argc, char** argv) {
    auto audio = restauro::EditService::kDevice;
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--null-output") audio = restauro::EditService::kNull;
    restauro::EditService s([](const std::string& l) { std::fwrite(l.data(), 1, l.size(), stdout); std::fputc('\n', stdout); std::fflush(stdout); },
                            argv[0], audio);
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        if (line.find("\"quit\"") != std::string::npos && line.size() < 20) break;
        s.handle(line);
    }
    return 0;
}
