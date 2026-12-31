#pragma once
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>

// Same 265-entry RUI layout as tools/build.py. Refuse unknown versions.
namespace direct {
namespace fs = std::filesystem;
inline std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    auto n = in.tellg();
    if (n < 8488 || n > 64*1024*1024) return {};
    std::string data(static_cast<size_t>(n), '\0');
    in.seekg(0);
    if (!in.read(data.data(), data.size())) return {};
    return data;
}

inline bool build(std::string& data, const std::string& ip, const std::string& port) {
    if (data.size()<8488 || ip.empty() || ip.find_first_not_of("0123456789.")!=std::string::npos ||
        port.empty() || port.find_first_not_of("0123456789")!=std::string::npos) return false;
    struct Entry { unsigned pos, size, offset; };
    std::vector<Entry> entries;
    for (unsigned i=0;i<265;++i) {
        Entry e{i<132 ? 16+i*32 : 4240+(i-132)*32};
        memcpy(&e.size,&data[e.pos],4);
        memcpy(&e.offset,&data[e.pos+16],4);
        entries.push_back(e);
    }
    std::sort(entries.begin(),entries.end(),[](auto a,auto b){return a.offset<b.offset;});
    unsigned next=8488;
    const std::string anchor="async mounted(){this.loader(\"core\",!0),await this.getServers(";
    auto at=data.find(anchor);
    if(at==std::string::npos || data.find(anchor,at+1)!=std::string::npos) return false;
    const std::string code =
        "if(rageApi.isALauncher){const root=document.documentElement;"
        "root.style.visibility='hidden';"
        "setTimeout(()=>{root.style.visibility='';},12000);"
        "this.launchGame({ip:'"+ip+"',port:"+port+",name:'"+ip+":"+port+"'},true);return;}";
    bool found=false;
    for(auto& e:entries) {
        if(e.offset!=next || e.size>data.size()-next) return false;
        next+=e.size;
        if(found) e.offset+=(unsigned)code.size();
        else if(at>=e.offset && at+anchor.size()<=next) {
            found=true;
            e.size+=(unsigned)code.size();
        }
    }
    if(!found) return false;
    for(auto& e:entries){
        memcpy(&data[e.pos],&e.size,4);
        memcpy(&data[e.pos+16],&e.offset,4);
    }
    data.insert(at+strlen("async mounted(){"),code);
    return true;
}

struct Session {
    fs::path file, backup;
    std::string active;
    ULONGLONG until=0;
    bool pending() const { return !active.empty(); }
    bool install(const std::wstring& dir,const char* ip,const char* port) {
        if(pending()) return false;
        file=fs::path(dir)/L"rui"/L"index.rui";
        backup=file.wstring()+L".direct-original";
        const auto temp=file.wstring()+L".direct-temp";
        std::error_code ec;
        if(fs::exists(backup,ec) || ec) return false;
        auto data=read(file);
        if(!build(data,ip,port)) return false;
        HANDLE h=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE) return false;
        DWORD n=0;
        bool written=WriteFile(h,data.data(),(DWORD)data.size(),&n,nullptr) && n==data.size() && FlushFileBuffers(h);
        CloseHandle(h);
        if(!written || !ReplaceFileW(file.c_str(),temp.c_str(),backup.c_str(),0,nullptr,nullptr)){
            DeleteFileW(temp.c_str());
            return false;
        }
        active=std::move(data);
        until=GetTickCount64()+45000;
        return true;
    }
    bool restore() {
        if(!pending()) return true;
        until=GetTickCount64()+5000;
        // Never overwrite a client update or another edit.
        if(read(file)!=active || !MoveFileExW(backup.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            return false;
        active.clear();
        return true;
    }
};
}
