// The JSON module, and the MCP server as an assistant sees it.
#include <filesystem>
#include <fstream>

#include "../src/mcp/server.h"
#include "support.h"

using namespace test;

TEST_SUITE("json") {
    TEST_CASE("round trip") {
        const std::string_view text = R"({"a":[1,-2.5e3,true,false,null],"b":{"c":"x\"\\\n\u00e7"},"d":[],"e":{}})";
        const auto v = Json::parse(text);
        REQUIRE(v);
        CHECK(v->find("b")->find("c")->wide() == L"x\"\\\n\u00e7");
        CHECK(v->find("a")->items()[1].number() == -2500);
        CHECK(v->write() == "{\"a\":[1,-2.5e3,true,false,null],\"b\":{\"c\":\"x\\\"\\\\\\n\xC3\xA7\"},\"d\":[],\"e\":{}}");
    }
    TEST_CASE("file names with half a surrogate pair survive") {
        const std::wstring odd = std::wstring(L"a") + wchar_t(0xD83D) + L"b";
        const std::string out = Json(odd).write();
        CHECK(out == "\"a\\ud83db\"");
        CHECK(Json::parse(out)->wide() == odd);
        CHECK(Json::parse("\"\\ud83d\\ude00\"")->string() == "\xF0\x9F\x98\x80");
    }
    TEST_CASE("broken text is refused") {
        for (const char* bad : {"", "{", "[1,]", "{\"a\"}", "{\"a\":1,}", "01", "1.", "-", "\"\\x\"", "\"\\u12g4\"", "\"open", "tru", "1 2", "{1:2}", "\"\n\"", "+1", "1e"})
            CHECK_MESSAGE(!Json::parse(bad), bad);
        CHECK_FALSE(Json::parse(std::string(100'000, '[')));
    }
}

namespace {

constexpr uint64_t GB = 1ull << 30;
constexpr const char* kMeta = R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}})";

struct Assistant {
    std::vector<Proposal> proposed;
    std::vector<std::wstring> excluded;
    mcp::Toolbox tools{sources()};
    mcp::Server server{tools};

    mcp::Sources sources() {
        mcp::Sources s;
        s.volumes = [] {
            Volume c, d;
            c.root = L"C:\\", c.total = 100 * GB, c.free = 40 * GB;
            d.root = L"D:\\", d.total = 200 * GB, d.free = 50 * GB;
            return std::vector{c, d};
        };
        s.scan = [](const std::wstring& root, ScanProgress&) {
            FakeDisk c(root);
            if (root == L"C:\\Users\\alex\\Videos") c.file(L"clip.mp4", GB);
            else
            if (root == L"C:\\") {
                c.file(L"Windows\\System32\\big.dll", 9 * GB);
                c.file(L"Users\\alex\\Videos\\holiday.mp4", 5 * GB);
                c.file(L"Users\\alex\\Videos\\clip.mp4", 1 * GB, 3);
                c.file(L"Users\\alex\\Games\\Racer\\game.pak", 3 * GB);
                c.file(L"Users\\alex\\old\\backup.zip", 2 * GB);
            } else {
                c.file(L"Films\\a.mkv", 7 * GB);
            }
            ScanResult r;
            r.tree = c.build();
            r.finishedAt = kNow;
            return r;
        };
        s.environment = [this](const Forest&) {
            KnownPaths p = fakePaths();
            p.excluded = excluded;
            p.videos = L"C:\\Users\\alex\\Videos";
            return std::make_shared<const Environment>(Environment{Protection(p), {}, {{L"Racer", L"C:\\Users\\alex\\Games\\Racer"}}, {}, kNow});
        };
        s.health = [] { return std::vector<DiskHealth>{}; };
        s.history = [](const std::wstring&) { return std::vector<Snapshot>{}; };
        s.propose = [this](const std::vector<Proposal>& p) {
            proposed.insert(proposed.end(), p.begin(), p.end());
            return proposed.size();
        };
        return s;
    }
    Json ask(const std::string& method, const std::string& params = "") {
        const std::string line = R"({"jsonrpc":"2.0","id":7,"method":")" + method + R"(","params":{)" + kMeta + (params.empty() ? "" : "," + params) + "}}";
        const auto r = Json::parse(server.handle(line));
        REQUIRE(r);
        CHECK(r->find("id")->number() == 7);
        return *r;
    }
    // The answer of a tool, or its error text as a string.
    Json use(const std::string& tool, const std::string& arguments = "{}") {
        const Json r = ask("tools/call", R"("name":")" + tool + R"(","arguments":)" + arguments);
        const Json* result = r.find("result");
        REQUIRE(result);
        CHECK(result->find("resultType")->string() == "complete");
        const std::string text = result->find("content")->items()[0].find("text")->string();
        return result->find("isError")->flag() ? Json(text) : *Json::parse(text);
    }
    void scan(const char* disk) { CHECK(use("scan_disk", std::string(R"({"path":")") + disk + "\"}").find("status")->string() == "ready"); }
};
int code(const Json& answer) { return answer.find("error") ? int(answer.find("error")->find("code")->number()) : 0; }

}  // namespace

TEST_SUITE("mcp") {
    TEST_CASE("the current protocol describes itself") {
        Assistant a;
        const Json r = a.ask("server/discover");
        CHECK(r.find("result")->find("supportedVersions")->items()[0].string() == "2026-07-28");
        CHECK(r.find("result")->find("capabilities")->find("tools"));
        CHECK(code(a.ask("resources/list")) == -32601);
        CHECK(code(a.ask("tools/call", R"("name":"delete_file")")) == -32602);
        CHECK(code(a.ask("tools/call", R"("name":"list_disks","arguments":[1])")) == -32602);
    }
    TEST_CASE("older clients shake hands first") {
        Assistant a;
        CHECK(code(*Json::parse(a.server.handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})"))) == -32602);
        const auto hello = Json::parse(a.server.handle(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{}}})"));
        CHECK(hello->find("result")->find("protocolVersion")->string() == "2025-06-18");
        CHECK(a.server.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty());
        CHECK(Json::parse(a.server.handle(R"({"jsonrpc":"2.0","id":2,"method":"ping"})"))->find("result")->isObject());
        const auto list = Json::parse(a.server.handle(R"({"jsonrpc":"2.0","id":"x","method":"tools/list"})"));
        CHECK(list->find("id")->string() == "x");
        CHECK(list->find("result")->find("tools")->items().size() == a.tools.tools().size());
        const auto unknown = Json::parse(a.server.handle(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"1999-01-01"}})"));
        CHECK(unknown->find("result")->find("protocolVersion")->string() == "2025-11-25");
    }
    TEST_CASE("nonsense gets an error, not a crash") {
        Assistant a;
        CHECK(code(*Json::parse(a.server.handle("{nonsense"))) == -32700);
        CHECK(code(*Json::parse(a.server.handle("[]"))) == -32600);
        CHECK(code(*Json::parse(a.server.handle("\xEF\xBB\xBF[]"))) == -32600);  // understood despite the mark
        CHECK(code(*Json::parse(a.server.handle(R"({"id":1})"))) == -32600);
        CHECK(code(*Json::parse(a.server.handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":[]})"))) == -32602);
        const auto old = Json::parse(a.server.handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"1900-01-01"}}})"));
        CHECK(code(*old) == -32022);
        CHECK(a.server.handle(R"({"jsonrpc":"2.0","id":1,"result":{}})").empty());
    }
    TEST_CASE("only one tool is not read-only, and none destroys") {
        Assistant a;
        const Json r = a.ask("tools/list");
        int writers = 0;
        for (const auto& t : r.find("result")->find("tools")->items()) {
            writers += !t.find("annotations")->find("readOnlyHint")->flag();
            CHECK_FALSE(t.find("annotations")->find("destructiveHint")->flag());
            CHECK(t.find("inputSchema")->find("type")->string() == "object");
        }
        CHECK(writers == 1);
    }
    TEST_CASE("looking around") {
        Assistant a;
        CHECK(a.use("list_folder", R"({"path":"C:\\"})").isString());  // not scanned yet
        CHECK(a.use("scan_disk", R"({"path":"Z:\\"})").isString());
        a.scan("c:/");
        a.scan("D:\\\\");
        const Json users = a.use("list_folder", R"({"path":"c:/users/ALEX/"})");
        CHECK(users.find("path")->wide() == L"C:\\Users\\alex");
        CHECK(users.find("entries")->items()[0].find("name")->string() == "Videos");
        CHECK(users.find("entries")->items()[0].find("bytes")->number() == double(6 * GB));
        const Json first = a.use("list_folder", R"({"path":"C:\\Users\\alex","limit":1})");
        CHECK(first.find("entries")->items().size() == 1);
        CHECK(first.find("not_listed")->find("entries")->number() == 2);
        const Json films = a.use("find_files", R"({"type":"video"})");
        CHECK(films.find("matches")->number() == 3);
        CHECK(films.find("files")->items()[0].find("path")->wide() == L"D:\\Films\\a.mkv");
        CHECK(a.use("find_files", R"({"type":"video","under":"C:\\Users\\alex\\Videos"})").find("matches")->number() == 2);
        CHECK(a.use("find_files", R"({"extension":".MP4","min_bytes":2000000000})").find("matches")->number() == 1);
        CHECK(a.use("find_files", R"({"type":"nonsense"})").isString());
        CHECK(a.use("find_files", R"({"limit":-1})").isString());
        CHECK(a.use("what_grew", R"({"disk":"C:\\"})").isString());
        a.tools.release();
        a.scan("C:\\\\Users\\\\alex\\\\Videos");  // then the disk around it: nothing counts twice
        a.scan("C:\\\\");
        CHECK(a.use("find_files", R"({"type":"video"})").find("matches")->number() == 2);
        CHECK(a.use("scan_disk", R"({"path":"C:\\Users"})").find("path")->string() == "C:\\");
        a.tools.release();
        CHECK(a.use("list_folder", R"({"path":"C:\\"})").isString());
    }
    TEST_CASE("proposals are checked and never delete") {
        Assistant a;
        a.scan("C:\\\\");
        const Json r = a.use("suggest_cleanup", R"({"items":[
            {"path":"C:\\users\\alex\\OLD\\backup.zip","reason":"old\nbackup"},
            {"path":"C:\\Windows\\System32\\big.dll","reason":"x"},
            {"path":"C:\\Users\\alex\\Videos","reason":"container"},
            {"path":"C:\\Users\\alex\\Games","reason":"holds an installed game"},
            {"path":"C:\\Users\\alex\\missing.bin","reason":"x"},
            {"path":"D:\\Films\\a.mkv","reason":"not scanned"},
            {"path":"C:\\Users\\alex\\old\\..\\..\\..\\Windows","reason":"x"},
            {"path":"\\\\server\\share","reason":"x"},
            {"path":"C:\\Users\\alex\\Videos\\clip.mp4"},
            5]})");
        REQUIRE(a.proposed.size() == 1);
        CHECK(a.proposed[0].path == L"C:\\Users\\alex\\old\\backup.zip");
        CHECK(a.proposed[0].reason == L"old backup");
        CHECK(r.find("listed")->items().size() == 1);
        CHECK(r.find("refused")->items().size() == 9);
        a.excluded = {L"C:\\Users\\alex\\old"};
        CHECK(a.use("suggest_cleanup", R"({"items":[{"path":"C:\\Users\\alex\\old\\backup.zip","reason":"again"}]})").find("listed")->items().empty());
        CHECK(a.proposed.size() == 1);
        CHECK(a.use("suggest_cleanup", R"({"items":[]})").isString());
    }
    TEST_CASE("the source has nothing that could delete, move or start") {
        int files = 0;
        for (const auto& f : std::filesystem::directory_iterator(DILIM_SOURCE_DIR "/src/mcp")) {
            std::ifstream in(f.path());
            const std::string code((std::istreambuf_iterator<char>(in)), {});
            REQUIRE_FALSE(code.empty());
            for (const char* bad : {"include \"../platform/deleter.h", "include \"../platform/mover.h", "DeleteFile", "MoveFile", "RemoveDirectory", "IFileOperation", "ShellExecute", "CreateProcess", "CreateFile", "ofstream", "filesystem"})
                CHECK_MESSAGE(code.find(bad) == std::string::npos, bad);
            ++files;
        }
        CHECK(files == 4);
    }
    TEST_CASE("proposals become careful suggestions") {
        FakeDisk c(L"C:\\");
        c.file(L"Users\\alex\\old\\backup.zip", 2 * GB);
        c.file(L"Windows\\x.dll", GB);
        const auto tree = c.build();
        const Protection protection(fakePaths());
        RuleInput in;
        in.forest = {tree.get()};
        in.protection = &protection;
        in.now = kNow;
        // The list is a file anybody could edit, so it is checked again.
        const auto s = fromProposals(in, {{L"C:\\Windows\\x.dll", L"evil"}, {L"C:\\Users\\alex\\gone", L"x"}, {L"C:\\Users\\alex\\old", L"Not needed"}});
        REQUIRE(s.size() == 1);
        CHECK(s[0].group == Group::Ai);
        CHECK(s[0].risk == Risk::High);
        CHECK(s[0].bytes == 2 * GB);
        CHECK(s[0].reason.str().find(L"Not needed") != std::wstring::npos);
    }
    TEST_CASE("the list on disk") {
        wchar_t temp[MAX_PATH];
        GetTempPathW(MAX_PATH, temp);
        const std::wstring folder = std::wstring(temp) + L"DilimTest-list-" + std::to_wstring(GetCurrentProcessId());
        const Store store(folder);
        CHECK(store.proposals().empty());
        CHECK(store.addProposals({{L"C:\\a", L"one", 1}, {L"C:\\b", L"two \"x\"", 2}}) == 2);
        const uint64_t stamp = store.proposalsStamp();
        CHECK(stamp != 0);
        CHECK(store.addProposals({{L"c:\\A", L"new", 3}}) == 2);
        REQUIRE(store.proposals().size() == 2);
        CHECK(store.proposals()[0].reason == L"new");
        CHECK(store.proposals()[1].reason == L"two \"x\"");
        store.dropProposal(L"C:\\b");
        CHECK(store.proposals().size() == 1);
        std::ofstream(std::filesystem::path(folder + L"\\ai-suggestions.json")) << "{broken";
        CHECK(store.proposals().empty());
        store.dropProposal({});
        CHECK(store.proposalsStamp() == 0);
        std::filesystem::remove_all(folder);
    }
}
