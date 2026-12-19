#include "shared/redis.hpp"
#include "shared/security.hpp"
#include <hiredis/hiredis.h>

namespace lore {
namespace {
Json::Value unpack(const redisReply *reply) {
    if (reply->type == REDIS_REPLY_NIL)
        return Json::Value();
    if (reply->type == REDIS_REPLY_INTEGER)
        return Json::Int64(reply->integer);
    if (reply->type == REDIS_REPLY_ARRAY) {
        Json::Value values(Json::arrayValue);
        for (size_t index = 0; index < reply->elements; ++index)
            values.append(unpack(reply->element[index]));
        return values;
    }
    ensure(reply->type != REDIS_REPLY_ERROR, 503, "redis_command_failed");
    return std::string(reply->str, reply->len);
}
}

Json::Value Redis::command(const std::vector<std::string> &arguments) const {
    timeval timeout{3, 0};
    auto context = std::unique_ptr<redisContext, decltype(&redisFree)>(
        redisConnectWithTimeout(env("REDIS_HOST", "redis").c_str(), envInt("REDIS_PORT", 6379), timeout),
        redisFree
    );
    ensure(context && !context->err, 503, "redis_unavailable");
    redisSetTimeout(context.get(), timeout);
    std::vector<const char *> values;
    std::vector<size_t> lengths;
    for (const auto &argument : arguments) {
        values.push_back(argument.data());
        lengths.push_back(argument.size());
    }
    auto reply = std::unique_ptr<redisReply, decltype(&freeReplyObject)>(
        static_cast<redisReply *>(
            redisCommandArgv(context.get(), static_cast<int>(values.size()), values.data(), lengths.data())
        ),
        freeReplyObject
    );
    ensure(reply != nullptr, 503, "redis_unavailable");
    return unpack(reply.get());
}

Sessions::Sessions(Redis redis) : redis_(std::move(redis)) {}

int Sessions::create(const std::string &user, const std::string &token) {
    auto result = redis_.command(
        {"EVAL", R"(
if redis.call('EXISTS','ban:'..ARGV[1]) == 1 then return -1 end
local epoch=tonumber(redis.call('GET','epoch:'..ARGV[1]) or '0')
redis.call('HSET',KEYS[1],'user',ARGV[1],'state','active','epoch',epoch)
redis.call('EXPIRE',KEYS[1],ARGV[2])
redis.call('SADD','sessions:'..ARGV[1],KEYS[1])
redis.call('EXPIRE','sessions:'..ARGV[1],ARGV[2])
return epoch
)",
         "1", "refresh:" + sha256(token), user, "2592000"}
    );
    ensure(result.asInt() >= 0, 403, "user_banned");
    return result.asInt();
}

std::pair<std::string, int> Sessions::rotate(const std::string &oldToken, const std::string &newToken) {
    auto result = redis_.command(
        {"EVAL", R"(
local user=redis.call('HGET',KEYS[1],'user')
if not user then return {'invalid'} end
if redis.call('EXISTS','ban:'..user)==1 then return {'banned'} end
local epoch=tonumber(redis.call('GET','epoch:'..user) or '0')
if redis.call('HGET',KEYS[1],'state')~='active' or tonumber(redis.call('HGET',KEYS[1],'epoch'))~=epoch then
  for _,key in ipairs(redis.call('SMEMBERS','sessions:'..user)) do redis.call('DEL',key) end
  redis.call('DEL','sessions:'..user)
  redis.call('INCR','epoch:'..user)
  return {'theft'}
end
redis.call('HSET',KEYS[1],'state','used')
redis.call('SREM','sessions:'..user,KEYS[1])
redis.call('HSET',KEYS[2],'user',user,'state','active','epoch',epoch)
redis.call('EXPIRE',KEYS[2],ARGV[1])
redis.call('SADD','sessions:'..user,KEYS[2])
redis.call('EXPIRE','sessions:'..user,ARGV[1])
return {'ok',user,tostring(epoch)}
)",
         "2", "refresh:" + sha256(oldToken), "refresh:" + sha256(newToken), "2592000"}
    );
    auto status = result[0].asString();
    ensure(status != "banned", 403, "user_banned");
    ensure(status == "ok", 401, status == "theft" ? "refresh_token_reuse" : "invalid_refresh_token");
    return {result[1].asString(), std::stoi(result[2].asString())};
}

void Sessions::logout(const std::string &user, const std::string &token) {
    auto result = redis_.command(
        {"EVAL", R"(
if redis.call('HGET',KEYS[1],'user')~=ARGV[1] then return 0 end
redis.call('DEL',KEYS[1])
redis.call('SREM','sessions:'..ARGV[1],KEYS[1])
return 1
)",
         "1", "refresh:" + sha256(token), user}
    );
    ensure(result.asInt() == 1, 401, "invalid_refresh_token");
}

void Sessions::revoke(const std::string &user, bool ban) {
    redis_.command(
        {"EVAL", R"(
if ARGV[2]=='1' then redis.call('SET','ban:'..ARGV[1],'1') end
redis.call('INCR','epoch:'..ARGV[1])
for _,key in ipairs(redis.call('SMEMBERS','sessions:'..ARGV[1])) do redis.call('DEL',key) end
redis.call('DEL','sessions:'..ARGV[1])
return 1
)",
         "0", user, ban ? "1" : "0"}
    );
}

void Sessions::unban(const std::string &user) {
    redis_.command({"DEL", "ban:" + user});
}

bool Sessions::banned(const std::string &user) const {
    return redis_.command({"EXISTS", "ban:" + user}).asInt() != 0;
}

bool Sessions::current(const Identity &identity) const {
    auto epoch = redis_.command({"GET", "epoch:" + identity.id});
    return identity.epoch == (epoch.isNull() ? 0 : std::stoi(epoch.asString()));
}
}
