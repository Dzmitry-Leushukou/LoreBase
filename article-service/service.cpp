#include "article-service/service.hpp"
#include "article-service/content.hpp"
#include <regex>
namespace lore::articles {
namespace {
int integer(const Request &request,const std::string &name,int fallback,int maximum) {
    auto value=request->getParameter(name);
    if (value.empty()) return fallback;
    ensure(std::regex_match(value,std::regex("[0-9]{1,7}")),400,"invalid_"+name);
    auto number=std::stoi(value);
    ensure(number>=0 && number<=maximum && (name!="limit" || number>0),400,"invalid_"+name);
    return number;
}
}
Service::Service(Store store) : store_(std::move(store)) {}
void Service::install() {
    apiRoute("/(?:nodes(?:/.*)?|search|diff)",{drogon::Get},[this](const Request &request) { return read(request); });
    apiRoute("/internal/seed",{drogon::Post},[this](const Request &request) {
        auto expected=env("ARTICLE_SEED_SECRET");
        ensure(!expected.empty() && request->getHeader("x-seed-secret")==expected,403,"seed_access_denied");
        auto body=requestBody(request);
        for (auto key : {"title","markdown","language","author_id"}) ensure(body[key].isString(),400,std::string(key)+"_required");
        return jsonResponse(store_.seed(body));
    });
}
drogon::HttpResponsePtr Service::read(const Request &request) {
    auto language=request->getParameter("lang"); if (language.empty()) language="en";
    ensure(language=="en" || language=="ru",400,"unsupported_language");
    auto parts=pathParts(request->path());
    Json::Value result;
    if (parts[0]=="search") {
        auto query=request->getParameter("q");
        ensure(query.size()<=500,400,"search_query_too_long");
        result=store_.search(query,language,request->getParameter("branch"),integer(request,"offset",0,1000000),integer(request,"limit",20,100));
    } else if (parts[0]=="diff") result=store_.diff(request->getParameter("from"),request->getParameter("to"));
    else if (parts.size()==1) result=store_.children("",language);
    else if (parts.size()==2) result=store_.node(parts[1],language);
    else if (parts.size()==3 && parts[2]=="children") result=store_.children(parts[1],language);
    else if (parts.size()>=4 && parts[2]=="translations") {
        ensure(parts[3]=="en" || parts[3]=="ru",400,"unsupported_language");
        if (parts.size()==4) result=store_.translation(parts[1],parts[3]);
        else if (parts.size()==5 && parts[4]=="history") result=store_.history(parts[1],parts[3],request->getParameter("before"),integer(request,"limit",30,100));
        else throw ApiError(404,"endpoint_not_found");
    } else throw ApiError(404,"endpoint_not_found");
    return jsonResponse(result,result.isMember("error") ? 404 : 200);
}
}
