// Test builds of the plugin only (/DDOMINO_LIVE_TEST): runs in.py from the folder %DOMINO_LIVE_TEST% inside FL and
// writes out.txt. "#all" in front: in every script's interpreter. A script that has _feed gets what the test build
// of the add-on sends to the time code port (port 17 in %DOMINO_LINK_MIDILOG%).
void TestHook() {
    static char dir[MAX_PATH] = "";
    static void* fed = nullptr;
    static FILE* midi = nullptr;
    if (!dir[0] && !GetEnvironmentVariableA("DOMINO_LIVE_TEST", dir, MAX_PATH)) return;
    std::string out;
    if (fed && midi) {
        std::string code;
        static std::string rest;
        char piece[4096];
        for (size_t n; (n = fread(piece, 1, sizeof piece, midi)) > 0;) rest.append(piece, n);
        clearerr(midi);
        for (size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1)) {
            double t;
            int port, used = 0;
            std::string line = rest.substr(0, end);
            if (sscanf_s(line.c_str(), "%lf %d %n", &t, &port, &used) == 2 && port == 17) code += "_feed('" + line.substr(used, line.find_last_not_of("\r ") + 1 - used) + "')\n";
        }
        if (!code.empty()) py::RunIn(fed, "from __main__ import _feed\n" + code, out);
        out.clear();
    }
    std::string in = std::string(dir) + "\\in.py", code;
    FILE* f = nullptr;
    if (fopen_s(&f, in.c_str(), "rb") || !f) return;
    char piece[4096];
    for (size_t n; (n = fread(piece, 1, sizeof piece, f)) > 0;) code.append(piece, n);
    fclose(f);
    DeleteFileA(in.c_str());
    bool ok = false;
    int id = 0, index = 0, used = 0;
    if (sscanf_s(code.c_str(), "#host %d %d %n", &id, &index, &used) == 2) {   // "#host 47 0 text": a call to FL that answers with text
        const char* r = (const char*)host->Dispatcher(hostTag, id, index, (intptr_t)(code.c_str() + used));
        ok = r != nullptr;
        out = r ? r : "none";
    } else if (sscanf_s(code.c_str(), "#notes %d %d %n", &id, &index, &used) == 2) {   // "#notes 3 1 pos,len,key,vel ...": into pattern 3 and the
        std::vector<FlNote> v;                                                         // selected channel, as if drawn in FL. 1 = empty it first
        FlNote k = {};
        for (const char* t = code.c_str() + used; sscanf_s(t, "%d,%d,%hd,%f", &k.position, &k.length, &k.key, &k.volume) == 4; t += strcspn(t, " "), t += strspn(t, " ")) {
            k.volume /= 127;
            v.push_back(k);
        }
        std::vector<char> b(sizeof(FlNotes) + v.size() * sizeof(FlNote));
        FlNotes* n = (FlNotes*)b.data();
        *n = {1, index, id, -1, (int)v.size()};
        if (!v.empty()) memcpy(n->notes, v.data(), v.size() * sizeof(FlNote));
        host->Dispatcher(hostTag, FHD_AddNotesToPR, 0, (intptr_t)n);
        ok = true;
    } else if (sscanf_s(code.c_str(), "#press %d", &id) == 1) {   // a button or menu item of the plugin
        Command(id);
        ok = true;
    } else if (!code.compare(0, 7, "#status")) {
        char t[1200] = "";
        WideCharToMultiByte(CP_UTF8, 0, shown.c_str(), -1, t, sizeof t, nullptr, nullptr);
        out = t;
        ok = true;
    } else if (code.compare(0, 4, "#all")) {
        ok = py::Run(code, out);
    } else if (py::Ready()) {
        for (void* i = py::f.PyInterpreterState_Head(); i; i = py::f.PyInterpreterState_Next(i)) {
            std::string one;
            if (!py::RunIn(i, code, one)) continue;
            ok = true;
            if (!one.empty()) out += one + "\n";
            if (one.find("ready to be fed") == std::string::npos) continue;
            fed = i;
            char log[MAX_PATH];
            if (GetEnvironmentVariableA("DOMINO_LINK_MIDILOG", log, MAX_PATH)) midi = _fsopen(log, "rb", _SH_DENYNO);
            if (midi) fseek(midi, 0, SEEK_END);
        }
    }
    std::string tmp = std::string(dir) + "\\out.tmp";
    if (!fopen_s(&f, tmp.c_str(), "wb") && f) {
        fprintf(f, "%d\n%s", ok, out.c_str());
        fclose(f);
        MoveFileExA(tmp.c_str(), (std::string(dir) + "\\out.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
    }
}
