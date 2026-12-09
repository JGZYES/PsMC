// json.h —— 极简 JSON DOM（仅解析，够启动器用）
#pragma once
#include <string>
#include <vector>
#include <utility>

namespace pmc {

class Json {
public:
    enum Type { Null, Bool, Num, Str, Arr, Obj };

    Type type = Null;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    static Json Parse(const std::string& text, std::string* err = nullptr);

    bool IsNull() const { return type == Null; }
    bool IsObj() const { return type == Obj; }
    bool IsArr() const { return type == Arr; }
    bool IsStr() const { return type == Str; }
    size_t size() const { return type == Arr ? arr.size() : (type == Obj ? obj.size() : 0); }

    const Json& operator[](const char* key) const;
    const Json& operator[](size_t i) const;
    const Json& operator[](int i) const;
    bool Has(const char* key) const;

    // 便捷取值
    std::string S(const char* key, const std::string& def = "") const;
    std::string AsStr(const std::string& def = "") const { return type == Json::Str ? str : def; }
    double N(const char* key, double def = 0) const;
    double AsNum(double def = 0) const { return type == Json::Num ? num : def; }
    bool B(const char* key, bool def = false) const;
private:
    friend class JsonParser;
};

} // namespace pmc
