#include "document_io.h"
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <locale>
#include <stdexcept>
#include <vector>
using namespace axon;
namespace {
void require(bool value) { if(!value) throw std::runtime_error("assertion failed"); }
void error(const std::function<void()>& action,const std::string& prefix) {
    try {action();} catch(const std::runtime_error& caught) {
        require(std::string(caught.what()).find(prefix)==0);return;
    }
    throw std::runtime_error("expected "+prefix);
}
Value list(std::vector<Value> values={}) {Value out;out.kind=Value::Kind::List;out.list=std::move(values);return out;}
Value dict(std::initializer_list<std::pair<const std::string,Value>> values) {
    Value out;out.kind=Value::Kind::Dict;out.dict=values;return out;
}
void unicode() {
    require(json_parse("\"\\u00f1\\u6c34\\ud83d\\ude80\"").s=="ñ水🚀");
    const std::string binary("a\0b\r\n\t\b\f",9);
    require(json_parse(json_stringify(Value::from(binary))).s==binary);
    require(json_parse(json_stringify(Value::from(std::string("ñ水🚀")))).s=="ñ水🚀");
    for(const std::string text:{"\"\\ud800\"","\"\\udc00\"","\"\\ud800\\u0041\"",
            "\"\\u12xz\"","\"\\x41\"","\"line\nfeed\"","\"unterminated"})
        error([&]{json_parse(text);},"JsonError:");
    for(const std::string& bytes:{std::string("\xc0\xaf",2),std::string("\xed\xa0\x80",3),
            std::string("\xf4\x90\x80\x80",4),std::string("\xe2\x82",2)}) {
        error([&]{json_parse("\""+bytes+"\"");},"JsonError:");
        error([&]{json_stringify(Value::from(bytes));},"JsonError:");
    }
}
void malformed_json() {
    for(const std::string text:{""," ","{\"a\":1","[1", "[1,]","{\"a\":1,}",
            "{\"a\" 1}","{a:1}","true junk","falsex","nul","+1","01","-01","1.",
            ".5","1e","1e+","--1","NaN","Infinity","1e400","1e-400", "{\"a\":1,\"a\":2}",
            "{\"a\":1,\"\\u0061\":2}"})
        error([&]{json_parse(text);},"JsonError:");
    require(json_parse(" \r\n{\"a\":[true,false,null,-1.25e2]} \t").dict.at("a").list[3].n==-125);
}
void numbers() {
    for(const double number:{0.0,-0.0,1.2345678901234567,0.1,
            std::numeric_limits<double>::max(),std::numeric_limits<double>::min(),
            std::numeric_limits<double>::denorm_min(),9007199254740991.0,
            std::nextafter(1.0,2.0),-9223372036854775808.0,9223372036854775808.0}) {
        const auto restored=json_parse(json_stringify(Value::from(number)));
        require(restored.kind==Value::Kind::Number && restored.n==number);
        if(number==0) require(std::signbit(number)==std::signbit(restored.n));
    }
    for(const double number:{std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) {
        error([&]{json_stringify(list({Value::from(number)}));},"JsonError:");
        error([&]{csv_stringify(list({list({Value::from(number)})}));},"CsvError:");
    }
    Value bytes;bytes.kind=Value::Kind::Bytes;bytes.bytes={1,2};
    error([&]{json_stringify(bytes);},"JsonError:");
    error([&]{json_stringify(Value::null(),33);},"JsonError:");
    require(json_stringify(dict({{"b",Value::from(2.0)},{"a",Value::from(1.0)}}))=="{\"a\":1,\"b\":2}");
}
void subnormal_numbers() {
    const double smallest=std::numeric_limits<double>::denorm_min();
    for(const double number:{smallest,-smallest,std::nextafter(smallest,1.0),
            1e-310,-1e-310,std::nextafter(std::numeric_limits<double>::min(),0.0)}) {
        const std::string encoded=json_stringify(Value::from(number));
        const auto restored=json_parse(encoded);
        if(restored.kind!=Value::Kind::Number || restored.n!=number)
            throw std::runtime_error("subnormal JSON roundtrip: "+encoded);
        const auto rows=csv_parse("value\n"+encoded+"\n");
        const auto& cell=rows.list[0].dict.at("value");
        if(cell.kind!=Value::Kind::Number || cell.n!=number)
            throw std::runtime_error("subnormal CSV inference: "+encoded);
    }
    for(const std::string token:{"1e400","-1e400","1e-400","-1e-400","4.9e-324junk","4.9e-324e"})
        error([&]{json_parse(token);},"JsonError:");
    require(csv_parse("value\n4.9e-324junk\n").list[0].dict.at("value").kind==Value::Kind::String);
}
void depth() {
    json_parse(std::string(128,'[')+"0"+std::string(128,']'));
    error([]{json_parse(std::string(129,'[')+"0"+std::string(129,']'));},"JsonError:");
    Value value=Value::null();for(int i=0;i<128;++i) value=list({value});
    json_stringify(value);
    value=list({value});error([&]{json_stringify(value);},"JsonError:");
}
void csv_multiline() {
    const auto rows=csv_parse("name,value\r\n\"one\r\ntwo\",\"say \"\"hi\"\"\"\r\n");
    require(rows.list.size()==1 && rows.list[0].dict.at("name").s=="one\r\ntwo");
    require(rows.list[0].dict.at("value").s=="say \"hi\"");
    require(csv_parse(csv_stringify(rows)).list[0].dict.at("name").s=="one\r\ntwo");
    require(csv_parse("a,b\n,\n").list[0].dict.at("b").s.empty());
    require(csv_parse("\n\na,b\n\n1,2\n\n").list.size()==1);
    require(csv_parse("a,b\n1,2").list[0].dict.at("b").n==2);
}
void csv_types() {
    const auto rows=list({dict({{"id",Value::from(std::string("000123"))},
        {"flag",Value::from(std::string("true"))},{"n",Value::from(1.2345678901234567)}})});
    const auto restored=csv_parse(csv_stringify(rows));
    require(restored.list[0].dict.at("id").s=="000123");
    require(restored.list[0].dict.at("flag").kind==Value::Kind::String);
    require(restored.list[0].dict.at("n").n==1.2345678901234567);
    const auto positional=list({list({Value::from(true),Value::from(false),Value::null(),Value::from(std::string())})});
    const auto positional_rows=csv_parse(csv_stringify(positional),',',false);
    require(positional_rows.list[0].dict.at("col0").b);
    require(positional_rows.list[0].dict.at("col1").kind==Value::Kind::Bool);
    require(positional_rows.list[0].dict.at("col2").s.empty()); // null becomes empty text.
    require(csv_parse("id\n\"42\"\n").list[0].dict.at("id").kind==Value::Kind::String);
    require(csv_parse("x\n1e400\n").list[0].dict.at("x").kind==Value::Kind::String);
}
void csv_schema() {
    const auto rows=list({dict({{"a",Value::from(1.0)}}),dict({{"a",Value::from(2.0)},
        {"b",Value::from(std::string("keep"))}})});
    require(csv_stringify(rows)=="a,b\n1,\n2,keep\n");
    const auto restored=csv_parse(csv_stringify(rows));
    require(restored.list[1].dict.at("b").s=="keep");
    const auto keys=list({dict({{"a,b",Value::from(std::string("x\ny"))},
        {"say\"hi",Value::from(2.0)}})});
    require(csv_parse(csv_stringify(keys)).list[0].dict.at("a,b").s=="x\ny");
    require(csv_parse("a\tb\n1\t2\n",'\t').list[0].dict.at("b").n==2);
}
void malformed_csv() {
    for(const std::string text:{"a,b\n\"unclosed,2", "a,b\nx\"y,2", "a,b\n\"x\"z,2",
            "a,a\n1,2", "a,b\n1", "a\n1,2"})
        error([&]{csv_parse(text);},"CsvError:");
    error([]{csv_stringify(list({list({})}));},"CsvError:");
    error([]{csv_stringify(list({dict({{"a",list({})}})}));},"CsvError:");
    error([]{csv_stringify(list({list({Value::from(1.0)}),list({})}));},"CsvError:");
    error([]{csv_parse("x",'"');},"CsvError:");
    require(csv_parse("").list.empty());require(csv_stringify(list()).empty());
}
class CommaDecimal final:public std::numpunct<char> {char do_decimal_point() const override{return ',';}};
void locale_independence() {
    const std::locale before=std::locale();
    struct Restore {std::locale prior;~Restore(){std::locale::global(prior);}} restore{before};
    std::locale::global(std::locale(before,new CommaDecimal));
    require(json_stringify(Value::from(1.25))=="1.25");
    require(json_parse("1.25").n==1.25);
    require(csv_parse("n\n1.25\n").list[0].dict.at("n").n==1.25);
    require(csv_stringify(list({list({Value::from(1.25)})}),';')=="1.25\n");
}
}
int main() {
    int failures=0;
    const std::vector<std::pair<std::string,std::function<void()>>> tests={
        {"Unicode and UTF-8",unicode},{"Malformed JSON",malformed_json},{"Finite numeric roundtrip",numbers},
        {"Subnormal JSON/CSV",subnormal_numbers},{"JSON depth",depth},{"Multiline CSV",csv_multiline},{"CSV scalar types",csv_types},
        {"CSV complete schema",csv_schema},{"Malformed CSV",malformed_csv},{"Locale independence",locale_independence}};
    for(const auto& test:tests) {
        try {test.second();std::cout<<"PASS "<<test.first<<'\n';}
        catch(const std::exception& error) {++failures;std::cerr<<"FAIL "<<test.first<<": "<<error.what()<<'\n';}
    }
    return failures?1:0;
}
