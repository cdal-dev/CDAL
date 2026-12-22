// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host_internal.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace bsx::lua {
namespace {
constexpr std::size_t max_keys=256, max_key=128, max_string=32768;
Script& script(lua_State* L) {
    void* user=nullptr; lua_getallocf(L,&user); return *static_cast<Script*>(user);
}
const char* unavailable(Script& s) {
    if(s.console) return "co-save is unavailable in the console";
    if(s.stopping || std::this_thread::get_id()!=s.owner.game_thread) return "co-save requires the script game thread";
    if(!s.cosave || !s.cosave_handle) return "co-save is disabled or unavailable";
    if(!s.cosave->ready(s.owner.api.self,s.cosave_handle)) return "co-save is waiting for the loaded slot";
    return nullptr;
}
int failure(lua_State* L,const char* text) { lua_pushnil(L); lua_pushstring(L,text); return 2; }
std::size_t encoded_size(const std::map<std::string,Script::SaveValue>& values) {
    std::size_t size=12;
    for(const auto& [key,value]:values)
        size+=4+key.size()+1+(std::holds_alternative<double>(value)?8:4+std::get<std::string>(value).size());
    return size;
}
void append_number(std::string& bytes,std::uint64_t value,unsigned size) {
    for(unsigned i=0;i<size;++i) bytes+=static_cast<char>(value>>(8*i));
}
std::string encode(Script& s) {
    std::string bytes="BSXLUA01";
    append_number(bytes,s.save_values.size(),4);
    for(const auto& [key,value]:s.save_values) {
        append_number(bytes,key.size(),4); bytes+=key;
        if(const auto* number=std::get_if<double>(&value)) {
            bytes+='n'; std::uint64_t bits{}; std::memcpy(&bits,number,8); append_number(bytes,bits,8);
        } else { const auto& text=std::get<std::string>(value); bytes+='s'; append_number(bytes,text.size(),4); bytes+=text; }
    }
    return bytes;
}
void decode(Script& s,const bsx_cosave_reader& reader) {
    s.save_values.clear();
    if(reader.status!=BSX_COSAVE_PRESENT) return;
    if(reader.size<12 || reader.size>BSX_COSAVE_MAX_BYTES || !reader.bytes || std::memcmp(reader.bytes,"BSXLUA01",8))
        throw std::runtime_error("invalid co-save format");
    const auto* bytes=static_cast<const std::uint8_t*>(reader.bytes);
    std::size_t pos=8;
    const auto number=[&](unsigned size) {
        if(pos+size>reader.size) throw std::runtime_error("truncated co-save");
        std::uint64_t value=0; for(unsigned i=0;i<size;++i) value|=std::uint64_t(bytes[pos++])<<(8*i); return value;
    };
    const auto text=[&](std::size_t max) {
        const auto size=number(4);
        if(size>max || size>reader.size-pos) throw std::runtime_error("co-save string bound");
        std::string value(reinterpret_cast<const char*>(bytes+pos),static_cast<std::size_t>(size)); pos+=size; return value;
    };
    const auto count=number(4);
    if(count>max_keys) throw std::runtime_error("co-save key bound");
    for(std::uint64_t i=0;i<count;++i) {
        auto key=text(max_key); if(key.empty() || s.save_values.count(key)) throw std::runtime_error("invalid co-save key");
        const auto type=number(1);
        if(type=='s') s.save_values.emplace(std::move(key),text(max_string));
        else if(type=='n') {
            const auto bits=number(8); double value{}; std::memcpy(&value,&bits,8);
            if(!std::isfinite(value)) throw std::runtime_error("invalid co-save number");
            s.save_values.emplace(std::move(key),value);
        } else throw std::runtime_error("invalid co-save value type");
    }
    if(pos!=reader.size) throw std::runtime_error("co-save trailing bytes");
}
int save_get(lua_State* L) {
    auto& s=script(L);
    if(const auto* why=unavailable(s)) return failure(L,why);
    if(lua_type(L,1)!=LUA_TSTRING) return failure(L,"co-save key must be a string");
    std::size_t length=0; const auto* key=lua_tolstring(L,1,&length);
    if(!length || length>max_key) return failure(L,"co-save key must be 1..128 bytes");
    // Avoid owning temporaries across Lua allocation/longjmp.
    s.scratch.assign(key,length);
    const auto it=s.save_values.find(s.scratch);
    if(it==s.save_values.end()) { lua_pushnil(L); return 1; }
    if(const auto* number=std::get_if<double>(&it->second)) lua_pushnumber(L,*number);
    else { const auto& value=std::get<std::string>(it->second); lua_pushlstring(L,value.data(),value.size()); }
    return 1;
}
int save_set(lua_State* L) {
    auto& s=script(L);
    if(const auto* why=unavailable(s)) return failure(L,why);
    if(lua_type(L,1)!=LUA_TSTRING) return failure(L,"co-save key must be a string");
    std::size_t length=0; const auto* key=lua_tolstring(L,1,&length);
    if(!length || length>max_key) return failure(L,"co-save key must be 1..128 bytes");
    const auto type=lua_type(L,2);
    if(type!=LUA_TSTRING && type!=LUA_TNUMBER) return failure(L,"co-save values must be strings or finite numbers");
    std::size_t size=0;
    const char* value=type==LUA_TSTRING?lua_tolstring(L,2,&size):nullptr;
    const double numeric=type==LUA_TNUMBER?lua_tonumber(L,2):0;
    if(size>max_string || !std::isfinite(numeric)) return failure(L,"co-save value limit or non-finite number");
    s.error.clear();
    try {
        const std::string name(key,length);
        auto proposed=s.save_values;
        if(type==LUA_TSTRING) proposed[name]=std::string(value,size); else proposed[name]=numeric;
        if(proposed.size()>max_keys || encoded_size(proposed)>BSX_COSAVE_MAX_BYTES) s.error="co-save size/key limit";
        else s.save_values.swap(proposed);
    } catch(...) { s.error="co-save allocation failed"; }
    if(!s.error.empty()) return failure(L,s.error.c_str());
    lua_pushboolean(L,true); return 1;
}
}
void setup_save_module(lua_State* L,int table) {
    lua_newtable(L);
    lua_pushcfunction(L,save_get); lua_setfield(L,-2,"get");
    lua_pushcfunction(L,save_set); lua_setfield(L,-2,"set");
    lua_setfield(L,table,"save");
}
// Called before a script stops. A reload gets these values back, so editing a file
// or settings.ini doesn't undo what the script stored since the last game save.
void keep_save_values(Script& s) {
    if(!s.cosave || !s.cosave_handle || !s.save_delivered) return;
    if(!s.cosave->ready(s.owner.api.self,s.cosave_handle)) return;
    s.save_carry=Script::SaveCarry{s.folder,s.save_base,s.save_values,s.owner.world_epoch.load(std::memory_order_acquire)};
}
void register_save(Script& s) {
    s.save_delivered=false; s.save_base.clear();
    if(s.console || s.manifest.lua_api<3 || s.owner.api.api_version<3 || !s.owner.api.get_service) return;
    auto* api=static_cast<const bsx_cosave_service_v1*>(s.owner.api.get_service(BSX_COSAVE_SERVICE));
    if(!api || api->struct_size<sizeof(*api) || api->version!=1 || !api->register_data || !api->unregister_data || !api->ready) return;
    auto folder=s.folder;
    std::transform(folder.begin(),folder.end(),folder.begin(),[](unsigned char c){return c>='A'&&c<='Z'?char(c+32):char(c);});
    // Stable folder identity only, independent of source changes/approval hashes.
    const auto name=changes_fingerprint({{"cosave-script-folder",folder}});
    bsx_cosave_callbacks callbacks{sizeof(callbacks),
        [](void* user,bsx_cosave_writer* writer)->int {
            auto& script=*static_cast<Script*>(user);
            if(script.stopping || script.state!="on" || std::this_thread::get_id()!=script.owner.game_thread) return 0;
            try {
                auto bytes=encode(script);
                if(writer->write(writer->context,bytes.data(),static_cast<std::uint32_t>(bytes.size()))!=BSX_OK) return 0;
                script.save_base=std::move(bytes);
                return 1;
            }
            catch(...) { return 0; }
        },
        [](void* user,const bsx_cosave_reader* reader) {
            auto& script=*static_cast<Script*>(user);
            if(script.stopping || std::this_thread::get_id()!=script.owner.game_thread) return;
            try {
                decode(script,*reader);
                script.save_base=reader->status==BSX_COSAVE_PRESENT
                    ? std::string(static_cast<const char*>(reader->bytes),reader->size) : std::string();
                script.save_delivered=true;
                // Only for the same script in the same loaded game, with the same data on disk.
                if(script.save_carry && script.save_carry->folder==script.folder &&
                   script.save_carry->base==script.save_base &&
                   script.save_carry->world_epoch==script.owner.world_epoch.load(std::memory_order_acquire))
                    script.save_values=std::move(script.save_carry->values);
                script.save_carry.reset();
            }
            catch(const std::exception& e) { script.save_values.clear(); script.save_carry.reset(); script.owner.log(BSX_LOG_WARN,"["+script.folder+"] "+e.what()); }
        },&s};
    if(api->register_data(s.owner.api.self,name.c_str(),&callbacks,&s.cosave_handle)==BSX_OK) s.cosave=api;
}
}
