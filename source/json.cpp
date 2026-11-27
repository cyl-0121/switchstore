// =============================================================================
//  json.cpp  --  minimal JSON DOM parser used for catalogue + config files.
//
//  Written for the shop because pulling in a full parser is unnecessary: the
//  catalogue schema is tiny and predictable.  The parser is exception free
//  (the project is built with -fno-exceptions) and reports errors through a
//  std::string.
// =============================================================================
#include "shop.hpp"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>

// -----------------------------------------------------------------------------
// Unicode -> UTF-8
// -----------------------------------------------------------------------------
static void Utf8Append(std::string* out, unsigned cp)
{
    if (cp <= 0x7F)
    {
        out->push_back((char)cp);
    }
    else if (cp <= 0x7FF)
    {
        out->push_back((char)(0xC0 | (cp >> 6)));
        out->push_back((char)(0x80 | (cp & 0x3F)));
    }
    else if (cp >= 0xD800 && cp <= 0xDFFF)
    {
        out->push_back('?');    // lone surrogate, should not happen
    }
    else if (cp <= 0xFFFF)
    {
        out->push_back((char)(0xE0 | (cp >> 12)));
        out->push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out->push_back((char)(0x80 | (cp & 0x3F)));
    }
    else
    {
        out->push_back((char)(0xF0 | (cp >> 18)));
        out->push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out->push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out->push_back((char)(0x80 | (cp & 0x3F)));
    }
}

// -----------------------------------------------------------------------------
// JsonValue
// -----------------------------------------------------------------------------
JsonValue::~JsonValue()
{
    for (size_t i = 0; i < arr.size(); i++)
        delete arr[i];
    for (size_t i = 0; i < obj.size(); i++)
        delete obj[i].value;
}

const JsonValue* JsonValue::get(const char* key) const
{
    if (kind != OBJECT)
        return NULL;
    for (size_t i = 0; i < obj.size(); i++)
    {
        if (obj[i].key == key)
            return obj[i].value;
    }
    return NULL;
}

std::string JsonValue::getString(const char* key, const char* def) const
{
    const JsonValue* v = get(key);
    if (!v || v->kind != STRING)
        return std::string(def);
    return v->str;
}

int64_t JsonValue::getInt(const char* key, int64_t def) const
{
    const JsonValue* v = get(key);
    if (!v)
        return def;
    if (v->kind == NUMBER)
        return v->isInt ? v->i64 : (int64_t)v->num;
    if (v->kind == STRING)
        return (int64_t)strtoll(v->str.c_str(), NULL, 10);
    return def;
}

bool JsonValue::getBool(const char* key, bool def) const
{
    const JsonValue* v = get(key);
    if (!v)
        return def;
    if (v->kind == BOOL)
        return v->b;
    if (v->kind == NUMBER)
        return v->num != 0.0;
    return def;
}

// -----------------------------------------------------------------------------
// Recursive descent parser
// -----------------------------------------------------------------------------
namespace
{

struct Parser
{
    const char* s;
    const char* e;
    std::string err;
    int         depth;

    Parser(const char* begin, const char* end) : s(begin), e(end), depth(0) {}

    bool fail(const char* msg)
    {
        if (err.empty())
            err = msg;
        return false;
    }

    void skipWs()
    {
        while (s < e)
        {
            char c = *s;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                s++;
            else
                break;
        }
    }

    bool parseValue(JsonValue** out);
    bool parseString(std::string* out);
    bool parseNumber(JsonValue* v);
    bool parseArray(JsonValue* v);
    bool parseObject(JsonValue* v);
};

bool Parser::parseString(std::string* out)
{
    if (s >= e || *s != '"')
        return fail("expected string");
    s++;

    out->clear();
    while (s < e)
    {
        unsigned char c = (unsigned char)*s;
        if (c == '"')
        {
            s++;
            return true;
        }
        if (c == '\\')
        {
            s++;
            if (s >= e)
                return fail("bad escape");
            char esc = *s++;
            switch (esc)
            {
                case '"':  out->push_back('"');  break;
                case '\\': out->push_back('\\'); break;
                case '/':  out->push_back('/');  break;
                case 'b':  out->push_back('\b'); break;
                case 'f':  out->push_back('\f'); break;
                case 'n':  out->push_back('\n'); break;
                case 'r':  out->push_back('\r'); break;
                case 't':  out->push_back('\t'); break;
                case 'u':
                {
                    if (e - s < 4)
                        return fail("bad \\u escape");
                    unsigned cp = 0;
                    for (int i = 0; i < 4; i++)
                    {
                        char h = s[i];
                        unsigned d;
                        if (h >= '0' && h <= '9')      d = (unsigned)(h - '0');
                        else if (h >= 'a' && h <= 'f') d = (unsigned)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') d = (unsigned)(h - 'A' + 10);
                        else return fail("bad hex digit");
                        cp = (cp << 4) | d;
                    }
                    s += 4;

                    // Combine surrogate pairs.
                    if (cp >= 0xD800 && cp <= 0xDBFF && (e - s) >= 6 && s[0] == '\\' && s[1] == 'u')
                    {
                        unsigned lo = 0;
                        bool ok = true;
                        for (int i = 0; i < 4; i++)
                        {
                            char h = s[2 + i];
                            unsigned d;
                            if (h >= '0' && h <= '9')      d = (unsigned)(h - '0');
                            else if (h >= 'a' && h <= 'f') d = (unsigned)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') d = (unsigned)(h - 'A' + 10);
                            else { ok = false; break; }
                            lo = (lo << 4) | d;
                        }
                        if (ok && lo >= 0xDC00 && lo <= 0xDFFF)
                        {
                            unsigned full = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                            Utf8Append(out, full);
                            s += 6;
                            break;
                        }
                    }
                    Utf8Append(out, cp);
                    break;
                }
                default:
                    return fail("unknown escape");
            }
            continue;
        }
        if (c < 0x20)
            return fail("control character in string");
        out->push_back((char)c);
        s++;
    }
    return fail("unterminated string");
}

bool Parser::parseNumber(JsonValue* v)
{
    const char* start = s;
    bool isInt = true;
    if (s < e && (*s == '-' || *s == '+'))
        s++;
    while (s < e)
    {
        char c = *s;
        if (c >= '0' && c <= '9')
            s++;
        else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')
        {
            isInt = false;
            s++;
        }
        else
            break;
    }
    if (s == start)
        return fail("expected number");

    std::string tmp(start, (size_t)(s - start));
    v->kind = JsonValue::NUMBER;
    v->isInt = isInt;
    if (isInt)
    {
        errno = 0;
        v->i64 = (int64_t)strtoll(tmp.c_str(), NULL, 10);
        v->num = (double)v->i64;
    }
    else
    {
        errno = 0;
        v->num = strtod(tmp.c_str(), NULL);
        v->i64 = (int64_t)v->num;
    }
    return true;
}

bool Parser::parseArray(JsonValue* v)
{
    v->kind = JsonValue::ARRAY;
    s++;    // '['
    skipWs();
    if (s < e && *s == ']')
    {
        s++;
        return true;
    }
    for (;;)
    {
        JsonValue* item = new JsonValue();
        if (!parseValue(&item))
        {
            delete item;
            return false;
        }
        v->arr.push_back(item);

        skipWs();
        if (s >= e)
            return fail("unterminated array");
        if (*s == ',')
        {
            s++;
            continue;
        }
        if (*s == ']')
        {
            s++;
            return true;
        }
        return fail("expected , or ] in array");
    }
}

bool Parser::parseObject(JsonValue* v)
{
    v->kind = JsonValue::OBJECT;
    s++;    // '{'
    skipWs();
    if (s < e && *s == '}')
    {
        s++;
        return true;
    }
    for (;;)
    {
        JsonMember m;
        if (!parseString(&m.key))
            return false;
        skipWs();
        if (s >= e || *s != ':')
            return fail("expected :");
        s++;
        skipWs();
        m.value = new JsonValue();
        if (!parseValue(&m.value))
        {
            delete m.value;
            return false;
        }
        v->obj.push_back(m);

        skipWs();
        if (s >= e)
            return fail("unterminated object");
        if (*s == ',')
        {
            s++;
            skipWs();
            continue;
        }
        if (*s == '}')
        {
            s++;
            return true;
        }
        return fail("expected , or } in object");
    }
}

bool Parser::parseValue(JsonValue** out)
{
    if (++depth > 64)
    {
        depth--;
        return fail("nesting too deep");
    }

    JsonValue* v = *out;
    skipWs();
    if (s >= e)
    {
        depth--;
        return fail("unexpected end of input");
    }

    bool ok = false;
    char c = *s;

    if (c == '{')
    {
        ok = parseObject(v);
    }
    else if (c == '[')
    {
        ok = parseArray(v);
    }
    else if (c == '"')
    {
        v->kind = JsonValue::STRING;
        ok = parseString(&v->str);
    }
    else if (c == 't')
    {
        if (e - s >= 4 && memcmp(s, "true", 4) == 0)
        {
            s += 4;
            v->kind = JsonValue::BOOL;
            v->b = true;
            ok = true;
        }
        else
            fail("bad literal");
    }
    else if (c == 'f')
    {
        if (e - s >= 5 && memcmp(s, "false", 5) == 0)
        {
            s += 5;
            v->kind = JsonValue::BOOL;
            v->b = false;
            ok = true;
        }
        else
            fail("bad literal");
    }
    else if (c == 'n')
    {
        if (e - s >= 4 && memcmp(s, "null", 4) == 0)
        {
            s += 4;
            v->kind = JsonValue::NUL;
            ok = true;
        }
        else
            fail("bad literal");
    }
    else
    {
        ok = parseNumber(v);
    }

    depth--;
    return ok;
}

} // namespace

JsonValue* JsonParse(const std::string& text, std::string* err)
{
    const char* b = text.c_str();
    const char* t = b + text.size();

    Parser p(b, t);

    // Skip a UTF-8 BOM when present.
    if (t - b >= 3 && (unsigned char)b[0] == 0xEF && (unsigned char)b[1] == 0xBB && (unsigned char)b[2] == 0xBF)
    {
        p.s = b + 3;
    }

    JsonValue* root = new JsonValue();
    if (!p.parseValue(&root))
    {
        if (err)
            *err = p.err.empty() ? "parse error" : p.err;
        delete root;
        return NULL;
    }
    p.skipWs();
    if (p.s != p.e)
    {
        if (err)
            *err = "trailing garbage after JSON value";
        delete root;
        return NULL;
    }
    return root;
}

void JsonFree(JsonValue* v)
{
    delete v;
}
