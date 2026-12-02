/**
 * runtime/src/document_io.cpp
 * ────────────────────────────
 * Native CSV + JSON parsers. No external dependencies.
 */
#include "../include/document_io.h"
#include "../include/interpreter.h"

#include <sstream>
#include <fstream>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <algorithm>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>

namespace axon {

// ─────────────────────────────────────────────────────────────
// File type detection
// ─────────────────────────────────────────────────────────────
FileType detect_file_type(const std::string& path) {
    auto dot = path.rfind('.');
    if (dot == std::string::npos) return FileType::Text;

    std::string ext = path.substr(dot + 1);
    for (char& c : ext) c = (char)tolower((unsigned char)c);

    if (ext == "csv" || ext == "tsv")    return FileType::CSV;
    if (ext == "json" || ext == "jsonl") return FileType::JSON;
    if (ext == "pdf")                    return FileType::PDF;
    if (ext == "docx" || ext == "doc")   return FileType::DOCX;
    if (ext == "xlsx" || ext == "xls")   return FileType::XLSX;
    if (ext == "jpg"  || ext == "jpeg"
     || ext == "png"  || ext == "bmp"
     || ext == "gif"  || ext == "webp")  return FileType::Image;
    if (ext == "wav"  || ext == "mp3"
     || ext == "flac" || ext == "ogg"
     || ext == "m4a")                    return FileType::Audio;
    if (ext == "txt"  || ext == "md"
     || ext == "log"  || ext == "yaml"
     || ext == "toml" || ext == "ini")   return FileType::Text;
    return FileType::Text;
}


namespace {
[[noreturn]] void json_error(const std::string& message) {
    throw std::runtime_error("JsonError: " + message);
}
[[noreturn]] void csv_error(const std::string& message) {
    throw std::runtime_error("CsvError: " + message);
}
// Locale-independent finite doubles. Preserve nonrepresentable CSV tokens as text;
// JSON callers reject them. Avoid silently underflowing a nonzero token to zero.
bool finite_number(const std::string& token, double& value) {
    std::istringstream input(token);
    input.imbue(std::locale::classic());
    input >> std::noskipws >> value;
    if (input.bad() || !input.eof() || !std::isfinite(value)) return false;
    // libc++ may set failbit for ERANGE while returning a valid nonzero subnormal.
    // Accept only that case after complete consumption; overflow/syntax failures
    // and underflow to zero must still be rejected.
    if (input.fail() && std::fpclassify(value) != FP_SUBNORMAL) return false;
    if (value == 0) {
        const auto exponent = token.find_first_of("eE");
        const std::string mantissa = token.substr(0, exponent);
        if (mantissa.find_first_of("123456789") != std::string::npos) return false;
    }
    return true;
}
std::string number_text(double number, bool csv) {
    if (!std::isfinite(number)) {
        if (csv) csv_error("non-finite number cannot be serialized");
        json_error("non-finite number cannot be serialized");
    }
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10) << number;
    return output.str();
}
void csv_delimiter(char delimiter) {
    if (delimiter == '\0' || delimiter == '\r' || delimiter == '\n' || delimiter == '"')
        csv_error("invalid delimiter");
}
struct CsvField { std::string text; bool quoted=false; };
using CsvRow=std::vector<CsvField>;
std::vector<CsvRow> csv_records(const std::string& text, char delimiter) {
    std::vector<CsvRow> records;
    CsvRow row;
    CsvField field;
    bool quoted=false, closed=false, started=false;
    auto finish_field=[&] { row.push_back(std::move(field));field=CsvField{};closed=false; };
    auto finish_row=[&] {
        // Keep the legacy convention of ignoring physically empty lines.
        if (started || !row.empty()) { finish_field();records.push_back(std::move(row));row=CsvRow{}; }
        started=false;
    };
    for (size_t i=0;i<text.size();++i) {
        const char c=text[i];
        if (quoted) {
            if (c=='"') {
                if (i+1<text.size() && text[i+1]=='"') {field.text+='"';++i;}
                else {quoted=false;closed=true;}
            } else field.text+=c;
            continue;
        }
        if (c==delimiter) {started=true;finish_field();}
        else if (c=='\r' || c=='\n') {
            finish_row();
            if (c=='\r' && i+1<text.size() && text[i+1]=='\n') ++i;
        } else if (closed) csv_error("unexpected content after closing quote");
        else if (c=='"') {
            if (!field.text.empty()) csv_error("quote in unquoted field");
            started=true;quoted=true;field.quoted=true;
        } else {started=true;field.text+=c;}
    }
    if (quoted) csv_error("unterminated quoted field");
    finish_row();
    return records;
}
Value csv_value(const CsvField& field) {
    if (!field.quoted) {
        if (field.text=="true" || field.text=="TRUE") return Value::from(true);
        if (field.text=="false" || field.text=="FALSE") return Value::from(false);
        double number=0;
        if (!field.text.empty() && finite_number(field.text,number)) return Value::from(number);
    }
    return Value::from(field.text);
}
std::string csv_field(const std::string& text, char delimiter, bool force=false) {
    const bool quoted=force || text.find_first_of(std::string(1,delimiter)+"\r\n\"")!=std::string::npos;
    if (!quoted) return text;
    std::string result="\"";
    for (char c:text) {if(c=='"') result+='"';result+=c;}
    return result+'"';
}
std::string csv_cell(const Value& value, char delimiter) {
    switch(value.kind) {
        case Value::Kind::Null:return ""; // CSV has no distinct null representation.
        case Value::Kind::Bool:return value.b?"true":"false";
        case Value::Kind::Number:return number_text(value.n,true);
        case Value::Kind::String: {
            CsvField raw{value.s,false};
            const bool needs_type_quote=csv_value(raw).kind!=Value::Kind::String;
            return csv_field(value.s,delimiter,needs_type_quote || value.s.empty());
        }
        default:csv_error("cells must be string, finite number, bool or null");
    }
}
class DataJsonReader {
    const std::string& text; size_t pos=0;
    void ws() { while(pos<text.size() && (text[pos]==' '||text[pos]=='\t'||text[pos]=='\r'||text[pos]=='\n')) ++pos; }
    char peek() const { return pos<text.size()?text[pos]:'\0'; }
    void take(char c) { if(peek()!=c) json_error("invalid JSON"); ++pos; }
    unsigned hex4() {
        unsigned result=0;
        for(int i=0;i<4;++i) {
            if(pos>=text.size()) json_error("incomplete JSON Unicode escape");
            unsigned char c=static_cast<unsigned char>(text[pos++]);
            result<<=4;
            if(c>='0'&&c<='9') result|=c-'0';
            else if(c>='a'&&c<='f') result|=c-'a'+10;
            else if(c>='A'&&c<='F') result|=c-'A'+10;
            else json_error("invalid JSON Unicode escape");
        }
        return result;
    }
    static void utf8(std::string& out,unsigned cp) {
        if(cp<0x80) out+=static_cast<char>(cp);
        else if(cp<0x800) { out+=static_cast<char>(0xc0|(cp>>6)); out+=static_cast<char>(0x80|(cp&63)); }
        else if(cp<0x10000) { out+=static_cast<char>(0xe0|(cp>>12)); out+=static_cast<char>(0x80|((cp>>6)&63)); out+=static_cast<char>(0x80|(cp&63)); }
        else { out+=static_cast<char>(0xf0|(cp>>18)); out+=static_cast<char>(0x80|((cp>>12)&63)); out+=static_cast<char>(0x80|((cp>>6)&63)); out+=static_cast<char>(0x80|(cp&63)); }
    }
    std::string string() {
        take('"'); std::string out;
        while(pos<text.size()) {
            unsigned char c=static_cast<unsigned char>(text[pos++]);
            if(c=='"') return out;
            if(c<32) json_error("unescaped JSON control character");
            if(c=='\\') {
                if(pos>=text.size()) json_error("incomplete JSON escape");
                switch(text[pos++]) {
                    case '"':out+='"';break; case '\\':out+='\\';break; case '/':out+='/';break;
                    case 'b':out+='\b';break;case 'f':out+='\f';break;case 'n':out+='\n';break;
                    case 'r':out+='\r';break;case 't':out+='\t';break;
                    case 'u': {
                        unsigned cp=hex4();
                        if(cp>=0xd800 && cp<=0xdbff) {
                            take('\\');take('u');unsigned low=hex4();
                            if(low<0xdc00||low>0xdfff) json_error("invalid JSON surrogate pair");
                            cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
                        } else if(cp>=0xdc00&&cp<=0xdfff) json_error("unpaired JSON surrogate");
                        utf8(out,cp);break;
                    }
                    default:json_error("invalid JSON escape");
                }
            } else if(c<128) out+=static_cast<char>(c);
            else {
                unsigned cp=0,min=0;int extra=0;
                if(c>=0xc2&&c<=0xdf) {cp=c&31;min=0x80;extra=1;}
                else if(c>=0xe0&&c<=0xef) {cp=c&15;min=0x800;extra=2;}
                else if(c>=0xf0&&c<=0xf4) {cp=c&7;min=0x10000;extra=3;}
                else json_error("invalid JSON UTF-8");
                for(int i=0;i<extra;++i) {
                    if(pos>=text.size()) json_error("incomplete JSON UTF-8");
                    unsigned char next=static_cast<unsigned char>(text[pos++]);
                    if((next&0xc0)!=0x80) json_error("invalid JSON UTF-8 continuation");
                    cp=(cp<<6)|(next&63);
                }
                if(cp<min||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff)) json_error("invalid JSON code point");
                utf8(out,cp);
            }
        }
        json_error("unterminated JSON string");
    }
    Value value(unsigned depth) {
        if(depth>128) json_error("JSON nesting limit exceeded");
        ws(); char c=peek();
        if(c=='"') return Value::from(string());
        if(c=='{'||c=='[') {
            const bool object=c=='{';++pos;ws();
            Value out;out.kind=object?Value::Kind::Dict:Value::Kind::List;
            const char close=object?'}':']';
            if(peek()==close) {++pos;return out;}
            for(;;) {
                ws();std::string key;
                if(object) { key=string();ws();take(':'); }
                Value item=value(depth+1);
                if(object) { if(!out.dict.emplace(key,std::move(item)).second) json_error("duplicate JSON key"); }
                else out.list.push_back(std::move(item));
                ws();if(peek()==close) {++pos;return out;}take(',');
            }
        }
        for(const auto& literal : {std::string("true"),std::string("false"),std::string("null")}) {
            if(text.compare(pos,literal.size(),literal)==0) {
                pos+=literal.size();return literal=="null"?Value::null():Value::from(literal=="true");
            }
        }
        const size_t start=pos;
        if(peek()=='-') ++pos;
        if(peek()=='0') ++pos;
        else {
            if(peek()<'1'||peek()>'9') json_error("invalid JSON value");
            while(peek()>='0'&&peek()<='9') ++pos;
        }
        if(peek()=='.') {++pos;if(peek()<'0'||peek()>'9') json_error("invalid JSON fraction");while(peek()>='0'&&peek()<='9') ++pos;}
        if(peek()=='e'||peek()=='E') {++pos;if(peek()=='+'||peek()=='-') ++pos;if(peek()<'0'||peek()>'9') json_error("invalid JSON exponent");while(peek()>='0'&&peek()<='9') ++pos;}
        double number=0;
        const std::string token=text.substr(start,pos-start);
        if(!finite_number(token,number)) json_error("JSON number out of range");
        return Value::from(number);
    }
public:
    explicit DataJsonReader(const std::string& input):text(input) {}
    Value parse() {Value result=value(0);ws();if(pos!=text.size()) json_error("trailing JSON content");return result;}
};

std::string json_quote(const std::string& text) {
    std::string output="\"";
    const char* hex="0123456789abcdef";
    for (unsigned char c:text) {
        if(c=='"' || c=='\\') {output+='\\';output+=static_cast<char>(c);}
        else if(c<32) {output+="\\u00";output+=hex[c>>4];output+=hex[c&15];}
        else output+=static_cast<char>(c);
    }
    output+='"';
    // Reuse the same UTF-8 validation as parsing, including overlong sequences.
    (void)DataJsonReader(output).parse();
    return output;
}
void json_write(const Value& value, std::ostringstream& output, int indent, unsigned depth) {
    if(depth>128) json_error("JSON nesting limit exceeded");
    switch(value.kind) {
        case Value::Kind::Null:output<<"null";return;
        case Value::Kind::Bool:output<<(value.b?"true":"false");return;
        case Value::Kind::Number:output<<number_text(value.n,false);return;
        case Value::Kind::String:output<<json_quote(value.s);return;
        case Value::Kind::List:case Value::Kind::Dict:break;
        default:json_error("unsupported JSON value type");
    }
    const bool object=value.kind==Value::Kind::Dict;
    const size_t count=object?value.dict.size():value.list.size();
    output<<(object?'{':'[');
    std::vector<std::string> keys;
    if(object) {for(const auto& entry:value.dict) keys.push_back(entry.first);std::sort(keys.begin(),keys.end());}
    for(size_t i=0;i<count;++i) {
        if(i) output<<',';
        if(indent) output<<'\n'<<std::string((depth+1)*static_cast<unsigned>(indent),' ');
        if(object) output<<json_quote(keys[i])<<(indent?": ":":");
        json_write(object?value.dict.at(keys[i]):value.list[i],output,indent,depth+1);
    }
    if(count && indent) output<<'\n'<<std::string(depth*static_cast<unsigned>(indent),' ');
    output<<(object?'}':']');
}
} // namespace

Value csv_parse(const std::string& text, char delimiter, bool has_header) {
    csv_delimiter(delimiter);
    Value result;result.kind=Value::Kind::List;
    const auto records=csv_records(text,delimiter);
    if(records.empty()) return result;
    std::vector<std::string> headers;
    std::set<std::string> names;
    for(size_t i=0;i<records[0].size();++i) {
        std::string name=has_header?records[0][i].text:"col"+std::to_string(i);
        if(!names.insert(name).second) csv_error("duplicate header name");
        headers.push_back(std::move(name));
    }
    for(size_t i=has_header?1:0;i<records.size();++i) {
        if(records[i].size()!=headers.size()) csv_error("inconsistent column count");
        Value row;row.kind=Value::Kind::Dict;
        for(size_t j=0;j<headers.size();++j) row.dict[headers[j]]=csv_value(records[i][j]);
        result.list.push_back(std::move(row));
    }
    return result;
}
std::string csv_stringify(const Value& data, char delimiter) {
    csv_delimiter(delimiter);
    if(data.kind!=Value::Kind::List) csv_error("rows must be a list");
    if(data.list.empty()) return "";
    const auto kind=data.list.front().kind;
    if(kind!=Value::Kind::Dict && kind!=Value::Kind::List) csv_error("rows must contain dictionaries or lists");
    std::set<std::string> names;
    size_t columns=data.list.front().list.size();
    for(const auto& row:data.list) {
        if(row.kind!=kind) csv_error("rows must use the same container type");
        if(kind==Value::Kind::Dict) {for(const auto& entry:row.dict) names.insert(entry.first);}
        else if(row.list.size()!=columns) csv_error("inconsistent column count");
    }
    std::vector<std::string> headers(names.begin(),names.end());
    if(kind==Value::Kind::Dict) columns=headers.size();
    if(columns==0) csv_error("cannot serialize rows with zero columns");
    std::ostringstream output;
    if(kind==Value::Kind::Dict) {
        for(size_t i=0;i<columns;++i) {if(i) output<<delimiter;output<<csv_field(headers[i],delimiter,headers[i].empty());}
        output<<'\n';
    }
    for(const auto& row:data.list) {
        for(size_t i=0;i<columns;++i) {
            if(i) output<<delimiter;
            if(kind==Value::Kind::List) output<<csv_cell(row.list[i],delimiter);
            else {const auto found=row.dict.find(headers[i]);if(found!=row.dict.end()) output<<csv_cell(found->second,delimiter);}
        }
        output<<'\n';
    }
    return output.str();
}
Value json_parse(const std::string& text) { return DataJsonReader(text).parse(); }
std::string json_stringify(const Value& value, int indent) {
    if(indent<0 || indent>32) json_error("indent must be an integer from 0 through 32");
    std::ostringstream output;
    output.imbue(std::locale::classic());
    json_write(value,output,indent,0);
    return output.str();
}
} // namespace axon
