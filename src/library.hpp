#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <functional>
#include <map>
#include <string>

namespace aurora {
using Json = nlohmann::json;
namespace fs = std::filesystem;
using Path = fs::path;
using std::string;
using Picker = std::function<Path(const string &action, const Path &suggested)>;
struct Trash {
    std::function<bool(const Path &)> confirm;
    std::function<void(const Path &)> move;
};
bool chinese(string tag);
string readFile(const Path &, size_t limit = 128u << 20);
void writeFile(const Path &, const string &);
string base64(const string &);
string decode64(const string &);

// Paths are authorized by the OS file chooser or an OS open-file event.
// The editor refers to an opened document only by its opaque key.
class Library {
    Path home_;
    Picker choose_;
    Trash trash_;
    Json records_;
    void commit();
    bool trashFile(const string &id, const string &base);
    Json registerFile(const Path &, const Path &root = {});
    Path resolve(const string &);

  public:
    Library(Path home, Picker choose, Trash trash = {});
    Json open(const Path &);
    Json execute(const Json &msg, string locale);
};
} // namespace aurora
