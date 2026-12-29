// spotify.cpp  --  Spotify through Windows' media controls (SMTC) and the per-app volume mixer.
#include "spotify.hpp"
#include "vice_wheel_art.hpp"
#include "tenet_media.hpp"
#include "tenet_receipt.hpp"
#include "tenet_feedback.hpp"
#include "phone_shuffle.hpp"
#include "mixer_session.hpp"
#include "mixer_record.hpp"
#include <map>
#include <wrl/client.h>
#include "apple_music.hpp"
#include "spotify_capture.hpp"
#include "spotify_playback.hpp"
#include "radio_web.hpp"
#include "web_launch.hpp"
#include "vice_transport.hpp"
#include "linux_bridge.hpp"

#include <windows.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <psapi.h>
#include <shellapi.h>
#include <propsys.h>
#include <tlhelp32.h>
#include <winreg.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <vector>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <atomic>
#include <condition_variable>
#include <cmath>
#include <cwctype>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace fm {
namespace {

using namespace winrt::Windows::Media::Control;

LogFn g_log = nullptr;
bool g_in_helper = false;
SpotifySelection g_selection;
std::thread g_service;
std::mutex g_service_mu;
std::condition_variable g_service_cv;
bool g_available = false, g_capture = false, g_stopping = false;
std::atomic<bool> g_quit{false};
std::mutex g_mu;
SpotifyState g_state;
vice_transport::ExplicitPlay phoneResume{}; // protected by g_mu
std::atomic<bool> phoneResumePending{false};
enum : LONG { kCmdNext = 1, kCmdPrev = 2, kCmdShuffleOn = 3, kCmdShuffleOff = 4, kCmdRepeatOff = 5,
              kCmdRepeatOn = 100 };   // kCmdRepeatOn + n: repeat the song n more times (0 = until stopped)
std::deque<LONG> g_cmds;
std::atomic<SpotifyPlayback> g_playback{};
const char* const kName[5] = {"", "Spotify", "Apple Music", "TIDAL", "media app"};
std::atomic<int> g_seek_ms{0};

#define L(...) do { if (g_log) g_log(__VA_ARGS__); } while (0)

std::string narrow(const std::wstring& w)
{
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring lower(std::wstring s)
{
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

// A one-shot command lives only in the in-process Windows controller. A helper
// or Linux bridge cannot publish a usable generation or receive a request.
std::atomic<uint64_t> g_tenet_generation{1};
std::atomic<bool> g_tenet_waiting{false};
tenet_media::Request g_tenet_request{}; // under g_mu

bool tenet_native(SpotifyPlayback playback) {
    return playback.playing && playback.volume == kSpotifyQuietVolume;
}

bool tenet_id(const std::wstring& id, bool web) {
    if (web) return radio_web::session(id);
    const auto name = lower(id);
    return name == L"spotify.exe" || name == L"spotify" || name.find(L"spotifyab.spotifymusic_") == 0;
}

// Guard the entire controller iteration during the one observational retry.
std::atomic<bool> g_receipt_probe{false};
struct ReceiptProbe {
    bool active = false, refreshed = false;
    void enter() { active = true; g_receipt_probe.store(true); }
    ~ReceiptProbe() {
        if (!active) return;
        // An early return or failed live poll must not leave cached transport
        // or timing eligible for a later rewind. Nothing here drives a player.
        if (!refreshed) {
            std::lock_guard<std::mutex> lk(g_mu);
            g_state.found = g_state.playing = false;
            g_state.tenet_session = g_state.tenet_sample_ms = 0;
        }
        g_receipt_probe.store(false);
    }
};

struct TenetPlayer {
    tenet_media::Gap gap{};
    radio_web::Binding binding{};
    tenet_media::Verification check{};
    // LastUpdatedTime uses the WinRT clock. GetTickCount64 remains the
    // monotonic timeout and position-projection clock for the receipt.
    using SourceTime = decltype(winrt::clock::now());
    SourceTime dispatched{};
    void invalidate() {
        ++g_tenet_generation;
        if (g_tenet_waiting.exchange(false)) L("tenet: rewind discarded after player change");
        if (check.sent) L("tenet: #%u accepted seek verification interrupted after %llu ms",
            check.original.serial, (unsigned long long)(GetTickCount64()-check.sent));
        check = {};
    }

    void settle(uint64_t now, unsigned song, bool playing, double at, double duration,
                SourceTime updated, SourceTime observed) {
        if (!check.sent) return;
        const bool fresh = tenet_media::published_after(dispatched, updated, observed);
        const auto result = check.check(now, g_tenet_generation.load(), song, playing, at, duration, fresh);
        if (result == tenet_media::Result::waiting) return;
        const bool ok=result==tenet_media::Result::verified;
        L("tenet: #%u player timeline %s after %llu ms, observed %.3f s, requested %.3f s",
            check.original.serial, ok?"confirmed":"unconfirmed", (unsigned long long)(now-check.sent),
            at, check.original.destination*.001);
        if(ok)vice_tenet::confirm_restore(check.original.serial);
        check = {};
    }

    void process(const GlobalSystemMediaTransportControlsSessionManager& mgr,
                 const GlobalSystemMediaTransportControlsSession& s, const std::wstring& id,
                 unsigned song, uint32_t activation, bool stable) noexcept {
        if (!g_tenet_waiting.load()) return;
        try {
            tenet_media::Request cmd;
            std::string title, artist;
            {
                std::lock_guard<std::mutex> lk(g_mu);
                if (!g_tenet_waiting.exchange(false)) return;
                cmd = g_tenet_request;
                if (!g_cmds.empty() || g_state.song_id != cmd.song || !g_state.playing ||
                    g_state.tenet_session != cmd.generation || !g_state.found) {
                    L("tenet: skipped busy or replaced session");
                    return;
                }
                title = g_state.title;
                artist = g_state.artist;
            }
            const auto valid = [&] {
                return vice_tenet::current_restore(cmd.serial) && stable && cmd.fresh(GetTickCount64()) && !g_quit && !g_seek_ms.load() &&
                    !g_tenet_waiting.load() && cmd.generation == g_tenet_generation.load() &&
                    activation == cmd.activation && activation == g_selection.current() &&
                    song == cmd.song && tenet_native(g_playback.load()) &&
                    cmd.web == radio_web::enabled() && radio_web::same_binding(binding, radio_web::bound.load());
            };
            if (!valid() || !tenet_id(id, cmd.web) || (cmd.web && !radio_web::valid(binding))) {
                L("tenet: skipped stale request or changed route");
                return;
            }
            bool found = false;
            const auto sessions = mgr.GetSessions();
            if (!sessions) { L("tenet: player list unavailable"); return; }
            for (const auto& other : sessions) {
                if (!other || !tenet_id(std::wstring(other.SourceAppUserModelId()), cmd.web)) continue;
                if (found || other != s) { L("tenet: skipped ambiguous player"); return; }
                found = true;
            }
            if (!found) { L("tenet: skipped missing player"); return; }
            const auto propsRequest = s.TryGetMediaPropertiesAsync();
            const auto props = propsRequest ? propsRequest.get() : nullptr;
            const auto pb = s.GetPlaybackInfo();
            const auto tl = s.GetTimelineProperties();
            if (!props || !tl || !pb || pb.PlaybackStatus() != GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing ||
                narrow(std::wstring(props.Title())) != title || narrow(std::wstring(props.Artist())) != artist) {
                L("tenet: skipped changed track or paused player");
                return;
            }
            const auto controls = pb.Controls();
            const auto rate = pb.PlaybackRate();
            const auto target = tl.StartTime() + std::chrono::milliseconds(cmd.destination);
            const auto from = tl.MinSeekTime(), to = tl.MaxSeekTime();
            const auto updated = tl.LastUpdatedTime();
            const auto observed = winrt::clock::now();
            // A future-dated pre-seek sample must not later pass as a receipt.
            if (updated <= SourceTime{} || updated > observed) {
                L("tenet: skipped invalid player timestamp");
                return;
            }
            const auto pos = tl.Position() + (observed - updated);
            const double at = std::chrono::duration<double>(pos - tl.StartTime()).count();
            const double total = std::chrono::duration<double>(tl.EndTime() - tl.StartTime()).count();
            if (!controls || !controls.IsPlaybackPositionEnabled() || (rate && std::abs(rate.Value() - 1.0) > .01) ||
                (to > from && (target < from || target > to)) || !cmd.matches(GetTickCount64(), at, total) || !valid()) {
                L("tenet: skipped unavailable seek, timeline change or expired request");
                return;
            }
            // Exactly one request. Never change the transport state, volume, or queue.
            const auto sent = GetTickCount64();
            const auto dispatch = winrt::clock::now();
            const auto op = s.TryChangePlaybackPositionAsync(target.count());
            if (!op || !op.get()) { L("tenet: player declined absolute seek"); return; }
            gap = {};
            dispatched = dispatch;
            check = {cmd, sent};
            L("tenet: %s seek accepted, back %.2f s, awaiting timeline", cmd.web ? "RadioWeb" : "Spotify",
              at - cmd.destination * .001);
        } catch (...) { L("tenet: player unavailable, no retry"); }
    }
};

PhoneShuffle g_phone_shuffle;

uint32_t shuffle_key(){
    return PhoneShuffle::key(g_selection.current(),radio_web::enabled());
}

// Owned solely by run(). Never marshal a media object to the UI thread.
struct PlayerShuffle {
    GlobalSystemMediaTransportControlsSession selected{nullptr};
    radio_web::Binding binding{};
    uint32_t key=0, since=0;
    ULONGLONG due=0;
    void reset(){
        selected=nullptr;
        g_phone_shuffle.clear();
        due=0;
    }
    void poll(GlobalSystemMediaTransportControlsSessionManager const& mgr,
              GlobalSystemMediaTransportControlsSession const& s,
              GlobalSystemMediaTransportControlsSessionPlaybackInfo const& pb,
              const std::wstring& id, uint32_t activation) noexcept {
        const auto now=GetTickCount64();
        if((activation&7u)!=1u || now>=radio_web::phone_scan_until.load()){
            if(selected || g_phone_shuffle.pending.load())reset();
            return;
        }
        if(now<due && !g_phone_shuffle.pending.load())return;
        due=now+300;
        const auto request=g_phone_shuffle.pending.exchange(0);
        try{
            const bool web=radio_web::session(id);
            const auto bound=radio_web::bound.load();
            const auto tag=PhoneShuffle::key(activation,web);
            // Ordinary browser tabs and arbitrary apps with "spotify" in the name
            // do not represent the player's selected native Spotify session.
            const auto name=lower(id);
            const bool desktop=name==L"spotify.exe" || name==L"spotify" || name.find(L"spotifyab.spotifymusic_")==0;
            const auto controls=pb.Controls();
            const auto state=pb.IsShuffleActive();
            if((web ? !radio_web::valid(bound) : !desktop) || tag!=shuffle_key() ||
               !state || !controls || !controls.IsShuffleEnabled()){
                selected=nullptr;g_phone_shuffle.observed=0;return;
            }
            // Check live identity and reject duplicate sessions. Pick() can return
            // a cached session while paused, or the first of several app windows.
            bool matched=false;
            const auto sessions=mgr.GetSessions();
            if(!sessions){reset();return;}
            for(const auto& candidate:sessions){
                if(!candidate)continue;
                const auto other=lower(std::wstring(candidate.SourceAppUserModelId()));
                if(other!=name)continue;
                if(matched || candidate!=s){reset();return;}
                matched=true;
            }
            if(!matched){reset();return;}
            const bool on=state.Value();
            const bool same=selected && selected==s && key==tag && radio_web::same_binding(binding,bound);
            if(!same){
                selected=s;key=tag;binding=bound;since=uint32_t(now)&~1u;
            }
            if(same && PhoneShuffle::accepts(request,tag,GetTickCount(),since,on) &&
               !g_quit && activation==g_selection.current() && tag==shuffle_key() &&
               radio_web::same_binding(binding,radio_web::bound.load()) &&
               GetTickCount64()<radio_web::phone_scan_until.load()){
                g_phone_shuffle.observed=0;
                const auto op=s.TryChangeShuffleActiveAsync(!on);
                if(!op || !op.get()) L("vice-phone: player declined shuffle");
                else L("vice-phone: shuffle requested, awaiting player state");
                due=0;
                return; // only a later player report may update the UI
            }
            g_phone_shuffle.observed=PhoneShuffle::make(tag,uint32_t(now),on);
        }catch(...){reset();}
    }
};

// Spotify, or Spotifast (a lighter Spotify app: spotifast.exe, issue #65); "spotify" is not in "spotifast".
bool spotify_desktop_id(const std::wstring& aumid)
{
    const std::wstring a = lower(aumid);
    return a.find(L"spotify") != std::wstring::npos || a.find(L"spotifast") != std::wstring::npos;
}
bool is_spotify_app(const std::wstring& aumid)
{
    return radio_web::enabled() ? radio_web::session(aumid) : spotify_desktop_id(aumid);
}
bool is_tidal_app(const std::wstring& aumid) { return lower(aumid).find(L"tidal") != std::wstring::npos; }   // com.squirrel.TIDAL.TIDAL
// Any media app (#113): a player that isn't one of the three with a source of their own.
bool is_other_app(const std::wstring& aumid)
{
    // Switching target 1 to YouTube Music must not make Spotify a generic
    // media player. The dedicated shortcut also never belongs to target 4.
    return !aumid.empty() && !spotify_desktop_id(aumid) && !radio_web::session(aumid) &&
           !is_tidal_app(aumid) && !apple_is_app(aumid);
}
bool is_app(int target, const std::wstring& aumid)
{
    if (target == 4) return is_other_app(aumid);
    return target == 1 ? is_spotify_app(aumid) : target == 3 ? is_tidal_app(aumid) : apple_is_app(aumid);
}

bool is_browser(const std::wstring& aumid)
{
    const std::wstring a = lower(aumid);
    // Apps that show web pages inside themselves (OBS, Discord, Teams, ...) use Edge's web view
    // (msedgewebview2.exe): those aren't a browser with the web player open.
    if (a.find(L"webview") != std::wstring::npos) return false;
    for (const wchar_t* b : {L"chrome", L"msedge", L"firefox", L"opera", L"brave", L"vivaldi", L"308046b0af4a39cb"})
        if (a.find(b) != std::wstring::npos) return true;
    return false;
}

// The player's process names in the Windows volume mixer.
std::vector<std::wstring> mixer_names(const std::wstring& aumid)
{
    const std::wstring a = lower(aumid);
    if (radio_web::enabled() && radio_web::session(a)) return {L"chrome.exe"};
    if (is_spotify_app(a)) return {L"spotify.exe", L"spotifast.exe"};
    if (is_tidal_app(a)) return {L"tidalplayer.exe", L"tidal.exe"};   // TIDAL renders its audio in TIDALPlayer.exe
    if (apple_is_app(a)) return apple_mixer_names();
    if (a.find(L"msedge") != std::wstring::npos) return {L"msedge.exe"};
    if (a.find(L"firefox") != std::wstring::npos || a.find(L"308046b0af4a39cb") != std::wstring::npos) return {L"firefox.exe"};
    if (a.find(L"opera") != std::wstring::npos) return {L"opera.exe"};
    if (a.find(L"brave") != std::wstring::npos) return {L"brave.exe"};
    if (a.find(L"vivaldi") != std::wstring::npos) return {L"vivaldi.exe"};
    return {L"chrome.exe"};
}

// The program (lower-case "name.exe") of a process id; empty if it can't be read.
std::wstring exe_of_pid(DWORD pid)
{
    std::wstring name;
    if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH];
        DWORD n = MAX_PATH;
        if (QueryFullProcessImageNameW(h, 0, path, &n)) {
            name.assign(path, n);
            const size_t slash = name.find_last_of(L"\\/");
            if (slash != std::wstring::npos) name = name.substr(slash + 1);
        }
        CloseHandle(h);
    }
    return lower(name);
}

// A player Windows lists only by an id (no program name), such as Helium's "Helium.TRIUVDAG...": the program of the
// window that carries that id (browsers built on Chromium mark their windows so), else a running "<first part>.exe".
std::wstring exe_from_windows(const std::wstring& aumid)
{
    struct Find { const std::wstring* id; DWORD pid = 0; } f{&aumid};
    // PKEY_AppUserModel_ID ({9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3}, 5), here so no extra library is needed.
    static const PROPERTYKEY kAumid = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};
    EnumWindows([](HWND w, LPARAM p) -> BOOL {
        auto& f = *reinterpret_cast<Find*>(p);
        if (!IsWindowVisible(w)) return TRUE;
        IPropertyStore* store = nullptr;
        if (FAILED(SHGetPropertyStoreForWindow(w, IID_PPV_ARGS(&store))) || !store) return TRUE;
        PROPVARIANT v;
        PropVariantInit(&v);
        bool match = false;
        if (SUCCEEDED(store->GetValue(kAumid, &v)) && v.vt == VT_LPWSTR && v.pwszVal)
            match = _wcsicmp(v.pwszVal, f.id->c_str()) == 0;
        PropVariantClear(&v);
        store->Release();
        if (match) { GetWindowThreadProcessId(w, &f.pid); return FALSE; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&f));
    if (f.pid) {
        const std::wstring exe = exe_of_pid(f.pid);
        if (!exe.empty()) return exe;
    }
    // "<Name>.<anything>" with a running "<name>.exe".
    const size_t dot = aumid.find(L'.');
    if (dot == 0 || dot == std::wstring::npos) return {};
    const std::wstring want = lower(aumid.substr(0, dot)) + L".exe";
    std::wstring found;
    if (HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{sizeof pe};
        for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
            if (!_wcsicmp(pe.szExeFile, want.c_str())) { found = want; break; }
        CloseHandle(snap);
    }
    return found;
}

// Any media app (#113): the program whose sound is recorded and turned down, from what Windows calls the player:
// a browser, a desktop program whose name is "<something>.exe", or the program of the window that carries the
// player's id. Empty when it can't be told (a Store app): that one plays directly, not through the game.
std::wstring other_exe(const std::wstring& aumid)
{
    if (is_browser(aumid)) return mixer_names(aumid).front();
    std::wstring a = lower(aumid);
    const size_t slash = a.find_last_of(L"\\/");
    if (slash != std::wstring::npos) a = a.substr(slash + 1);
    if (a.size() > 4 && a.compare(a.size() - 4, 4, L".exe") == 0 && a.find(L'!') == std::wstring::npos) return a;
    if (aumid.find(L'!') != std::wstring::npos) return {};   // a Store app's id ("Package!App"): its own sandbox
    // Looked up at most every 5 s per player (this is asked on every poll).
    static std::wstring s_id, s_exe;
    static ULONGLONG s_at = 0;
    if (aumid != s_id || GetTickCount64() - s_at > 5000) {
        s_id = aumid;
        s_exe = exe_from_windows(aumid);
        s_at = GetTickCount64();
    }
    return s_exe;
}

// What the mod turned down, kept on disk until it is turned back up (#126). Only the controlling thread uses it.
MixerRecord g_mixer_record;

// Only the controlling thread (in process or in the helper) owns mixer writes.
// Hold a reference to exactly the session touched, not every future stream of
// the same executable. Delayed release lets an outgoing player pause first.
struct MixerSessions {
    struct Entry {
        Microsoft::WRL::ComPtr<ISimpleAudioVolume> volume;
        MixerSession level;
        ULONGLONG due=0;
    };
    std::map<std::wstring,Entry> sessions;
    void release_later(){
        const auto due=GetTickCount64()+1200;
        for(auto& [id,e]:sessions) if(!e.due)e.due=due;
    }
    void restore_due(ULONGLONG now){
        bool any=false;
        for(auto it=sessions.begin();it!=sessions.end();){
            auto& e=it->second;
            if(e.due && now>=e.due){
                e.level.restore(e.volume.Get());
                it=sessions.erase(it);
                any=true;
            }else ++it;
        }
        if(any && sessions.empty())g_mixer_record.clear();
    }
    void restore_all(){
        const bool had=!sessions.empty();
        for(auto& [id,e]:sessions)e.level.restore(e.volume.Get());
        sessions.clear();
        if(had)g_mixer_record.clear();
    }
    ~MixerSessions(){restore_all();}
};
int set_mixer_volume(MixerSessions& owner,const std::vector<std::wstring>& names,float v,bool unmute=false,
                     SpotifyMixerCheck* check=nullptr, bool web=false, bool repair=false,
                     radio_web::Binding opening={})
{
    int changed = 0;
    const auto chrome = std::find(names.begin(), names.end(), L"chrome.exe") != names.end();
    const auto binding = !chrome ? radio_web::Binding{} : opening.pid ? opening :
        web && !repair ? radio_web::bound.load() : radio_web::from_shortcut();
    // Without a verified shortcut, never lower every Chrome session on the PC.
    // Also keep the two Chrome targets mutually exclusive on this machine.
    if (chrome && (web ? !radio_web::valid(binding) : binding.pid != 0)) return 0;
    v = std::clamp(v, 0.0f, 1.0f);
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(&en)))) {
        if (check) check->failed = true;
        return 0;
    }
    IMMDeviceCollection* devs = nullptr;
    UINT ndev = 0;
    if (SUCCEEDED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devs))) devs->GetCount(&ndev);
    if (check && !ndev) check->failed = true;
    for (UINT d = 0; d < ndev; ++d) {
        IMMDevice* dev = nullptr;
        if (FAILED(devs->Item(d, &dev))) continue;
        IAudioSessionManager2* mgr = nullptr;
        if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&mgr)))) {
            IAudioSessionEnumerator* list = nullptr;
            if (SUCCEEDED(mgr->GetSessionEnumerator(&list))) {
                int count = 0;
                list->GetCount(&count);
                for (int i = 0; i < count; ++i) {
                    IAudioSessionControl* ctl = nullptr;
                    if (FAILED(list->GetSession(i, &ctl))) continue;
                    IAudioSessionControl2* ctl2 = nullptr;
                    if (SUCCEEDED(ctl->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(&ctl2)))) {
                        DWORD pid = 0;
                        ctl2->GetProcessId(&pid);
                        wchar_t path[MAX_PATH] = {};
                        if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
                            DWORD n = MAX_PATH;
                            QueryFullProcessImageNameW(h, 0, path, &n);
                            CloseHandle(h);
                        }
                        std::wstring exe = lower(path);
                        exe = exe.substr(exe.find_last_of(L'\\') + 1);
                        if (std::find(names.begin(), names.end(), exe) != names.end() &&
                            (!web || (exe==L"chrome.exe" && radio_web::owns(pid,binding)))) {
                            bool quiet = false;
                            ISimpleAudioVolume* vol = nullptr;
                            if (SUCCEEDED(ctl->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&vol)))) {
                                LPWSTR id=nullptr;
                                if(SUCCEEDED(ctl2->GetSessionInstanceIdentifier(&id)) && id){
                                    const auto key = web ? std::wstring(L"vice-air-ytm") : exe;
                                    float now_level=0.f;
                                    const bool known=SUCCEEDED(vol->GetMasterVolume(&now_level));
                                    const bool recover=known && MixerSession::same(now_level,kSpotifyQuietVolume);
                                    if (repair) {
                                        // Recover only our exact attenuation, never a user's mute,
                                        // 0%, 1%, or another non-default level. Never touch the mute flag.
                                        if (recover && SUCCEEDED(vol->SetMasterVolume(v,nullptr))) ++changed;
                                    } else {
                                        auto& entry=owner.sessions[id];
                                        entry.volume=vol;
                                        // A switch can fail while the previous player is still
                                        // active. Its mixer lease must be independent of this one.
                                        entry.due=opening.pid ? GetTickCount64()+2400 : 0;
                                        const float base=recover ? g_mixer_record.baseline(key,now_level) : -1.f;
                                        if(entry.level.apply(vol,v,unmute,base))++changed;
                                        // A session created after startup can still have the
                                        // quiet level left by an interrupted game.
                                        if (recover && base>0.01f && MixerSession::same(v,kSpotifyQuietVolume)
                                            && !entry.level.volume_owned) {
                                            entry.level.original=base;
                                            entry.level.written=now_level;
                                            entry.level.volume_owned=true;
                                        }
                                        if (entry.level.volume_owned && MixerSession::same(v,kSpotifyQuietVolume)
                                            && (!chrome || web)) g_mixer_record.note(key,entry.level.original);
                                        float actual;
                                        quiet = check && SUCCEEDED(vol->GetMasterVolume(&actual)) && MixerSession::same(actual,v);
                                    }
                                    CoTaskMemFree(id);
                                }
                                vol->Release();
                            }
                            if (check) check->observe(quiet);
                        }
                        ctl2->Release();
                    }
                    ctl->Release();
                }
                list->Release();
            }
            mgr->Release();
        }
        dev->Release();
    }
    if (devs) devs->Release();
    en->Release();
    return changed;
}

#include "web_start.inc"
#include "web_scrub.inc"

// Windows only says a browser is playing, not which site. The Spotify (and Apple Music) web player always
// names the song's album; a YouTube video or most other sites don't. So with player=auto a browser only
// counts when what it plays has an album, and a YouTube tab isn't taken for the web player.
bool has_album(GlobalSystemMediaTransportControlsSession const& s)
{
    try {
        const auto propsRequest = s.TryGetMediaPropertiesAsync();
        const auto p = propsRequest ? propsRequest.get() : nullptr;
        return p && !p.AlbumTitle().empty();
    } catch (...) {
        return false;
    }
}

// The song's cover picture, as the player publishes it to Windows' media controls (Spotify's album
// art, for one). The encoded picture (JPEG, PNG, …), read once per song.
std::shared_ptr<const std::vector<uint8_t>> read_thumbnail(GlobalSystemMediaTransportControlsSessionMediaProperties const& p)
{
    try {
        const auto ref = p.Thumbnail();
        if (!ref) return {};
        const auto stream = ref.OpenReadAsync().get();
        if (!stream) return {};
        const uint64_t size = stream.Size();
        if (!size || size > (8u << 20)) return {};
        winrt::Windows::Storage::Streams::DataReader reader(stream.GetInputStreamAt(0));
        if (!reader.LoadAsync((uint32_t)size).get()) return {};
        std::vector<uint8_t> bytes((size_t)size);
        reader.ReadBytes(winrt::array_view<uint8_t>(bytes.data(), bytes.data() + bytes.size()));
        return std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
    } catch (...) {
        return {};
    }
}

// Picks the player session for the target: its app first (unless player=browser), then a browser.
GlobalSystemMediaTransportControlsSession pick(GlobalSystemMediaTransportControlsSessionManager const& mgr, int target, std::string_view player,
                                                 tenet_media::Lookup& lookup)
{
    GlobalSystemMediaTransportControlsSession app{nullptr}, browser{nullptr}, any_browser{nullptr};
    if (target == 4) {
        // Any media app: the one playing; then the one Windows shows as current; then any.
        GlobalSystemMediaTransportControlsSession first{nullptr};
        const auto sessions = mgr.GetSessions();
        if (!sessions) return nullptr;
        int chrome_sessions=0;
        for (const auto& item : sessions)
            if (item && lower(std::wstring(item.SourceAppUserModelId())).find(L"chrome") != std::wstring::npos)
                ++chrome_sessions;
        const auto eligible = [&](const std::wstring& id) {
            if (!is_other_app(id)) return false;
            if (lower(id).find(L"chrome")==std::wstring::npos) return true;
            return chrome_sessions==1 && !radio_web::from_shortcut().pid;
        };
        for (auto const& s : sessions) {
            if (!s || !eligible(std::wstring{s.SourceAppUserModelId()})) continue;
            if (!first) first = s;
            const auto pb = s.GetPlaybackInfo();
            if (pb && pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing) return s;
        }
        if (auto c = mgr.GetCurrentSession(); c && eligible(std::wstring{c.SourceAppUserModelId()})) return c;
        return first;
    }
    if (target == 1 && radio_web::enabled()) {
        using tenet_media::Lookup;
        lookup=Lookup::invalid;
        if (!radio_web::valid(radio_web::bound.load())) return nullptr;
        const auto sessions=mgr.GetSessions();
        if (!sessions) return nullptr;
        for (auto const& s : sessions) {
            if (!s) return nullptr;
            const std::wstring id{s.SourceAppUserModelId()};
            if (radio_web::session(id)) {
                if (app) {lookup=Lookup::ambiguous;return nullptr;}
                app=s;
            } else if (lower(id).find(L".musicprofile.") != std::wstring::npos) {
                lookup=Lookup::ambiguous;
                return nullptr;
            }
        }
        lookup=app ? Lookup::selected : Lookup::absent;
        return app;
    }
    if (target < 1 || target > 3) return app;
    const auto sessions=mgr.GetSessions();
    if(!sessions)return nullptr;
    for (auto const& s : sessions) {
        if(!s)continue;
        const std::wstring id{s.SourceAppUserModelId()};
        if (!app && is_app(target, id)) app = s;
        else if (is_browser(id) && !radio_web::session(id)) {
            if (!any_browser) any_browser = s;
            if (!browser && has_album(s)) browser = s;
        }
    }
    if (player == "app") return app;
    if (player == "browser") return any_browser;
    return app ? app : browser;
}

void launch_app(int target)
{
    if (target == 1 && radio_web::enabled()) return;
    if (target == 1) ShellExecuteW(nullptr, L"open", L"spotify:", nullptr, nullptr, SW_SHOWMINNOACTIVE);
    else if (target == 3) ShellExecuteW(nullptr, L"open", L"tidal:", nullptr, nullptr, SW_SHOWMINNOACTIVE);   // protocol registered by the TIDAL desktop app
    else apple_launch_app();
}

bool start_helper();

void queue(LONG c)
{
    std::lock_guard<std::mutex> lk(g_mu);
    if (c == kCmdNext || c == kCmdPrev) ++g_tenet_generation;
    g_cmds.push_back(c);
}

// Under Wine: hand the wishes to the Linux bridge and take the player's state from it, in place of
// Windows' media controls. Returns when the controller is told to quit.
void run_linux_bridge()
{
    BridgeFile file;
    auto* c = static_cast<BridgeControl*>(file.open(L"control.bin", sizeof(BridgeControl)));
    if (!c) {
        L("spotify: couldn't open the file shared with the Linux bridge (%lu)", GetLastError());
        return;
    }
    c->want_play = 0;
    c->activation = 0;
    c->seek_total_ms = 0;
    c->volume = 0.f;
    c->cmd_w = 0;
    c->closing = 0;
    c->magic = kBridgeMagic;
    MemoryBarrier();
    c->session = static_cast<uint32_t>(GetTickCount64()) | 1u;
    L("spotify: running on Linux: Spotify is steered through the bridge");
    uint32_t beat = c->bridge_beat;
    ULONGLONG beat_at = 0;
    int told = -1;   // last thing said about the bridge: 1 here, 0 gone
    int chosen = 0;
    uint32_t old_state = 0;   // state_seq when Spotify was chosen: until it moves on, the file tells the past
    while (!g_quit) {
        Sleep(20);
        const ULONGLONG now = GetTickCount64();
        c->game_beat = c->game_beat + 1;
        const auto request = g_playback.load();
        c->volume = request.volume;
        c->activation = g_selection.current();
        c->want_play = request.playing;
        if (const int ms = g_seek_ms.exchange(0)) c->seek_total_ms += ms;
        if (c->bridge_beat != beat) { beat = c->bridge_beat; beat_at = now; }
        const bool here = beat_at && now - beat_at < kBridgeStaleMs;
        if (here != (told == 1) && (here || now - beat_at > 5000)) {
            told = here ? 1 : 0;
            L(here ? "spotify: the Linux bridge answers" : "spotify: the Linux bridge isn't running, so Spotify can't be used");
        }
        const int target = SpotifySelection::target(g_selection.current());
        std::lock_guard<std::mutex> lk(g_mu);
        while (!g_cmds.empty()) {
            c->cmds[c->cmd_w % 16] = static_cast<uint32_t>(g_cmds.front());
            g_cmds.pop_front();
            MemoryBarrier();
            c->cmd_w = c->cmd_w + 1;
        }
        if (target != chosen) { chosen = target; old_state = c->state_seq; }
        if (!here || target != 1) {
            g_state = SpotifyState{};
            g_state.target = target;
            continue;
        }
        const uint32_t a = c->state_seq;
        if (a == old_state) { g_state = SpotifyState{}; continue; }   // a moment without an answer is not "Spotify is closed"
        MemoryBarrier();
        if (a & 1) continue;
        SpotifyState st;
        st.target = 1;
        st.found = c->found != 0;
        st.playing = c->playing != 0;
        st.desktop_app = true;
        st.song_id = c->song_id;
        st.repeat = c->repeating != 0;
        st.pos_s = c->pos_s;
        st.len_s = c->len_s;
        st.title.assign(c->title, strnlen(c->title, sizeof c->title - 1));
        st.artist.assign(c->artist, strnlen(c->artist, sizeof c->artist - 1));
        MemoryBarrier();
        if (c->state_seq == a) g_state = std::move(st);
    }
    c->want_play = 0;
    c->closing = 1;
}

// The apps the mod turned down last time and couldn't turn back up (the game closed first): back to their level.
// One that isn't open now is put back when the mod next finds it, through the record's baseline.
void repair_left_turned_down()
{
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&repair_left_turned_down), &self);
    wchar_t path[MAX_PATH * 2] = {};
    GetModuleFileNameW(self, path, MAX_PATH * 2);
    std::wstring dir = path;
    dir = dir.substr(0, dir.find_last_of(L'\\') + 1) + L"gta6-custom-radio";
    if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    g_mixer_record.file = dir + L"\\mixer-restore.txt";
    g_mixer_record.load();
    if (g_mixer_record.volumes.empty()) return;
    MixerSessions repair;
    for (const auto& [key, v] : g_mixer_record.volumes) {
        const bool web = key == L"vice-air-ytm";
        // Legacy browser records cannot identify a Chrome profile safely.
        if (!web && (key == L"chrome.exe" || is_browser(key))) continue;
        if (set_mixer_volume(repair, {web ? L"chrome.exe" : key}, v, false, nullptr, web, true))
            L("media: restored %s after an interrupted session", web ? "YouTube Music" : narrow(key).c_str());
    }
}

void run()
{
    if (under_wine()) { run_linux_bridge(); return; }
    apple_music_init(g_log);
    GlobalSystemMediaTransportControlsSessionManager mgr{nullptr};
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        mgr = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    } catch (winrt::hresult_error const& e) {
        L("spotify: Windows media controls unavailable in this process (0x%08X)", (unsigned)e.code().value);
    } catch (...) {
        L("spotify: Windows media controls unavailable in this process");
    }
    repair_left_turned_down();
    if (!mgr && g_in_helper) {
        // Error 0x80070422 = a Windows service this needs is disabled: list the disabled services.
        if (SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE)) {
            DWORD need = 0, count = 0, resume = 0;
            EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32 | SERVICE_USER_SERVICE, SERVICE_STATE_ALL, nullptr, 0,
                                  &need, &count, &resume, nullptr);
            std::vector<BYTE> buf(need + 4096);
            resume = 0;
            if (EnumServicesStatusExW(scm, SC_ENUM_PROCESS_INFO, SERVICE_WIN32 | SERVICE_USER_SERVICE, SERVICE_STATE_ALL,
                                      buf.data(), (DWORD)buf.size(), &need, &count, &resume, nullptr)) {
                auto* e = reinterpret_cast<ENUM_SERVICE_STATUS_PROCESSW*>(buf.data());
                std::string off;
                for (DWORD i = 0; i < count; ++i) {
                    SC_HANDLE sv = OpenServiceW(scm, e[i].lpServiceName, SERVICE_QUERY_CONFIG);
                    if (!sv) continue;
                    DWORD n2 = 0;
                    QueryServiceConfigW(sv, nullptr, 0, &n2);
                    std::vector<BYTE> cb(n2 + 16);
                    auto* qc = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(cb.data());
                    if (QueryServiceConfigW(sv, qc, (DWORD)cb.size(), &n2) && qc->dwStartType == SERVICE_DISABLED) {
                        std::string n = narrow(e[i].lpServiceName);
                        if (off.size() + n.size() > 150) { L("spotify: disabled services: %s", off.c_str()); off.clear(); }
                        off += (off.empty() ? "" : ", ") + n;
                    }
                    CloseServiceHandle(sv);
                }
                if (!off.empty()) L("spotify: disabled services: %s", off.c_str());
            }
            CloseServiceHandle(scm);
        }
    }
    if (!mgr) {
        // The game runner blocks them here: run the controller in a small helper process instead.
        if (!g_in_helper && start_helper()) return;
        L("media: Windows media controls aren't available, so Spotify / Apple Music can't be controlled");
        return;
    }
    std::wstring last_key, last_aumid;
    ArtWindow cover_window;
    std::shared_ptr<const std::vector<uint8_t>> last_art;
    unsigned song_id = 0;
    // Repeat (issue #57). Spotify accepts Windows' repeat-one request and then ignores it, so the
    // controller repeats the song itself: just before it ends, back to its start. Each jump is one
    // more play; rep_left -1 = until stopped. A new song (a skip) ends it.
    bool rep_on = false;
    int rep_left = 0;
    unsigned rep_song = 0;
    ULONGLONG rep_jump_at = 0;
    bool launched = false, logged_none = false;
    float applied_vol = -1.f;
    ULONGLONG vol_check_at = 0;   // when to look at the player's sound streams again
    bool told_new_stream = false;
    int last_play = -1, cur_target = 0, last_status = -1;
    uint32_t cur_activation = 0;
    GlobalSystemMediaTransportControlsSession cur{nullptr};   // the player being steered
    bool you_paused = false;      // you paused the player in its app while Custom played it
    ULONGLONG our_pause_at = 0;   // when Custom last paused the player (its status lags behind)
    ULONGLONG play_asked_at = 0;  // when Custom last asked it to play (a play that lands mid-pause is dropped: asked again)
    bool seen_playing = false;    // playing at the last look
    bool unmute_next = false;     // unmute it with the next volume change
    ULONGLONG next_poll = 0;
    AppleWindowController apple;
    PlayerShuffle phoneShuffle;
    WebStarter webStarter;
    WebScrub webScrub;
    TenetPlayer tenet;
    MixerSessions mixer;
    SpotifyMixerPause pause;
    std::uint64_t mixer_deadline = 0;
    bool had_native_mixer = false; // survives a transiently missing Windows media session
    ULONGLONG fast_scan_until = 0;
    const AppleWindowHost apple_host{
        [&](float v, bool unmute) { set_mixer_volume(mixer, apple_mixer_names(), v, unmute); },
        [&]() { mixer.release_later(); },
        [&](bool play) {
            try {
                const auto sessions=mgr.GetSessions();
                if(!sessions)return;
                for (auto const& s : sessions)
                    if (s && apple_is_app(std::wstring{s.SourceAppUserModelId()})) {
                        if (play) s.TryPlayAsync().get(); else s.TryPauseAsync().get();
                        break;
                    }
            } catch (...) {}
        }
    };
    double seek_pos = 0;                 // Apple Music: where the last scrub sent it
    ULONGLONG seek_tick = 0, seek_hold_until = 0, phone_scan_due=0;

    while (!g_quit) {
        Sleep(GetTickCount64() < fast_scan_until ? 15 : 50);
        apple_music_tick();
        mixer.restore_due(GetTickCount64());
        if(!g_in_helper)webStarter.poll(mgr,mixer,fast_scan_until);
        // A phone switch must have a real, warm target. Do the session enumeration
        // here, off the game thread, only while the phone is asking about players.
        const auto check_now=GetTickCount64();
        if(check_now<radio_web::phone_scan_until.load() && check_now>=phone_scan_due){
            phone_scan_due=check_now+800;
            uint64_t mask=0;
            try{
                const auto sessions=mgr.GetSessions();
                if(sessions)for(const auto& candidate:sessions){
                    if(!candidate)continue;
                    const std::wstring id{candidate.SourceAppUserModelId()};
                    const auto name=lower(id);
                    if(radio_web::session(id))mask|=2;
                    else if(name==L"spotify.exe" || name==L"spotify" || name.find(L"spotifyab.spotifymusic_")==0)mask|=1;
                }
            }catch(...){mask=0;}
            radio_web::phone_sessions.store((check_now<<2)|mask);
        }
        const auto activation = g_selection.current();
        const auto request = g_playback.load();
        const int target = SpotifySelection::target(activation);
        const auto player = SpotifySelection::player(activation);
        const bool launch = SpotifySelection::launch(activation);
        // Leaving a player (other source, other app, or none): pause it and give it its volume back.
        if (activation != cur_activation) {
            webScrub.reset();
            tenet.invalidate();
            phoneShuffle.reset();
            our_pause_at = play_asked_at = 0;
            you_paused = seen_playing = false;
            cur_activation = activation;
            if(cur){
                try { cur.TryPauseAsync().get(); } catch (...) {}
                mixer.release_later();
            }
            apple_window_leave(apple, apple_host);
            cur = nullptr;
            pause = {};
            had_native_mixer = false;
            mixer_deadline = 0;
            cur_target = target;
            launched = logged_none = false;
            applied_vol = -1.f;
            unmute_next = target != 0;   // picked as the source: a player muted in the mixer gets unmuted
            last_play = -1;
            last_status = -1;
            last_key.clear();
            last_aumid.clear();
            std::lock_guard<std::mutex> lk(g_mu);
            g_state = SpotifyState{};
            g_state.target = target;
            g_cmds.clear();
        }
        // A remembered selection alone is not consent to launch an app or
        // change a mixer. An already controlled player can still be paused.
        if (!target || (!request.playing && !cur && !apple.active)) continue;
        // Apple Music window mode (see apple_music.cpp / apple_uia.cpp).
        if (target == 2 && player == "window") {
            if (apple_window_running()) {
                if (cur) { mixer.release_later(); cur = nullptr; last_aumid.clear(); }
                std::vector<AppleWindowCmd> cmds;
                {
                    std::lock_guard<std::mutex> lk(g_mu);
                    for (const LONG c : g_cmds)
                        if (c == kCmdNext || c == kCmdPrev || c == kCmdShuffleOn || c == kCmdShuffleOff)   // no repeat in window mode
                            cmds.push_back(c == kCmdNext ? AppleWindowCmd::next : c == kCmdPrev ? AppleWindowCmd::prev : AppleWindowCmd::shuffle);
                    g_cmds.clear();
                }
                apple_window_step(apple, request.playing != 0, request.volume, takeScrub(activation,song_id,false), cmds, apple_host);
                std::lock_guard<std::mutex> lk(g_mu);
                g_state.target = 2;
                g_state.found = apple.state.found;
                g_state.desktop_app = apple.state.found;
                g_state.playing = apple.state.playing;
                g_state.title = apple.state.title;
                g_state.artist = apple.state.artist;
                g_state.len_s = apple.state.len_s;
                g_state.pos_s = apple.state.pos_s;
                g_state.song_id = apple.state.song_id;
                continue;
            }
            apple_window_leave(apple, apple_host);
            {
                if (!logged_none) { logged_none = true; L("media: the Apple Music app isn't running"); }
                if (request.playing && launch && !launched) { launched = true; launch_app(2); L("media: starting the Apple Music app"); }
                std::lock_guard<std::mutex> lk(g_mu);
                g_state.target = 2;
                g_state.found = false;
                g_cmds.clear();
                continue;
            }
        }
        GlobalSystemMediaTransportControlsSession s{nullptr};
        using tenet_media::Lookup;
        Lookup lookup=Lookup::unknown;
        try { s = request.playing ? pick(mgr, target, player,lookup) : cur; } catch (...) {}
        ReceiptProbe probe;
        const auto unchanged=[&] {
            const auto& cmd=tenet.check.original;
            return tenet.gap.current(tenet.check,GetTickCount64(),g_tenet_generation.load(),
                g_selection.current(),song_id,
                !g_quit && !g_in_helper && target==1 && activation==cmd.activation &&
                !g_tenet_waiting.load() && !g_seek_ms.load() && tenet_native(g_playback.load()) &&
                !you_paused && seen_playing && last_play==1 && vice_tenet::current_restore(cmd.serial) &&
                radio_web::same_binding(tenet.binding,radio_web::bound.load()));
        };
        if (!s && cur && tenet.check.sent) {
            const unsigned serial=tenet.check.original.serial;
            if (lookup==Lookup::absent) {
                std::lock_guard<std::mutex> lk(g_mu);
                if (tenet.gap.begin(lookup,tenet.check,GetTickCount64(),unchanged() && g_cmds.empty()))
                    probe.enter();
            }
            const char* result=lookup==Lookup::ambiguous ? "ambiguous" : lookup==Lookup::absent ?
                "missing or outside retry window" : "enumeration or binding invalid";
            if (probe.active) {
                // No game-thread wait, no new state or timestamp, no use of the cached player as a fallback.
                Sleep(tenet_media::Gap::yield_ms);
                result="interrupted";
                if (unchanged()) {
                    Lookup second=Lookup::unknown;
                    try {
                        const auto observed=pick(mgr,target,player,second);
                        result=second==Lookup::absent?"still absent":second==Lookup::ambiguous?
                            "ambiguous on recheck":"identity or binding changed";
                        if (second==Lookup::selected && observed && observed==cur &&
                            std::wstring(observed.SourceAppUserModelId())==last_aumid && unchanged()) {
                            // Normal metadata poll below validates the song and playback before publication.
                            s=observed;
                            next_poll=0;
                            result="same session, awaiting fresh timeline";
                        }
                    } catch (...) {result="recheck unavailable";}
                }
            }
            L("tenet: #%u accepted seek session gap at %llu ms, recheck %u, %s",serial,
                (unsigned long long)(GetTickCount64()-tenet.check.sent),unsigned(probe.active),result);
        }

        std::wstring aumid;
        if (!tenet_media::read_identity(s,aumid)) {
            if (s && tenet.check.sent) L("tenet: player identity unavailable after selection");
            phoneShuffle.reset();
            if (cur) {
                tenet.invalidate();
                mixer.release_later();
                cur=nullptr;
                last_aumid.clear();
                unmute_next=true;
                last_play=-1;
                applied_vol=-1.f;
            }
            if (!logged_none) {
                logged_none = true;
                L("media: no %s player is open (start the %s app, or play something in the web player)", kName[target],
                  kName[target]);
            }
            if (!(target==1 && radio_web::enabled()) && SpotifySelection::should_launch(activation,request.playing != 0,launched) &&
                activation==g_selection.current() && !g_quit) {
                launched = true;
                launch_app(target);
                L("media: starting the %s app", kName[target]);
            }
            std::lock_guard<std::mutex> lk(g_mu);
            g_state.target = target;
            g_state.found = false;
            g_cmds.clear();
            last_status = -1;
            last_key.clear();
            continue;
        }
        logged_none = false;
        if (target == 1 && !g_in_helper) {
            const auto bound = radio_web::bound.load();
            if (!cur || cur != s || aumid != last_aumid || !radio_web::same_binding(bound, tenet.binding)) {
                tenet.invalidate();
                tenet.binding = bound;
            }
        }
        if (aumid != last_aumid) {
            // Switched to another player of the same app (e.g. app -> browser): restore the old one.
            if (cur && !last_aumid.empty()) {
                mixer.release_later();
                unmute_next=true;
            }
            our_pause_at = play_asked_at = 0;
            you_paused = seen_playing = false;
            last_key.clear();
            last_art.reset();
            next_poll=0;
            last_aumid = aumid;
            pause = {};
            mixer_deadline = 0;
            L("media: %s: using the player '%s'", kName[target], narrow(aumid).c_str());
            if (target == 4) {
                const std::wstring exe = other_exe(aumid);
                if (exe.empty()) L("media: its sound can't be recorded (no program name, a Store app?); it plays directly");
                else L("media: its sound is recorded from %s", narrow(exe).c_str());
            }
            applied_vol = -1.f;
            last_play = -1;
        }
        cur = s;
        if (target==1 && radio_web::session(aumid)!=radio_web::enabled()) continue;
        const std::wstring media_exe = target == 4 ? other_exe(aumid) : std::wstring();
        const auto names = target == 4 ? (media_exe.empty() ? std::vector<std::wstring>{} : std::vector<std::wstring>{media_exe})
                                       : mixer_names(aumid);

        try {
            // Repeat: back to the start of the song (the Apple Music app moves by its own slider).
            const auto restart_song = [&](double len_s) {
                tenet.invalidate();
                rep_jump_at = GetTickCount64();
                if (rep_left > 0 && --rep_left == 0) rep_on = false;   // its last repeat plays out
                L("media: repeat: the song plays again (%s)", rep_on ? (rep_left < 0 ? "until stopped" : (std::to_string(rep_left) + " more").c_str()) : "last time");
                if (cur_target == 2 && apple_is_app(aumid)) {
                    if (apple_seek_uia(0, len_s)) {
                        seek_pos = 0;
                        seek_tick = GetTickCount64();
                        seek_hold_until = seek_tick + 3000;
                        next_poll = 0;
                    } else L("media: couldn't move Apple Music's progress slider");
                } else if (const auto tl = s.GetTimelineProperties(); !tl || !s.TryChangePlaybackPositionAsync(tl.StartTime().count()).get())
                    L("media: the player didn't go back to the start of the song");
            };
            const auto repeating = [&] { return rep_on && song_id == rep_song; };
            if (!probe.active && activation == g_selection.current() && !g_quit) {
                // Volume first (Custom's volume and the distance fade when you're out of the car), so a player
                // that is about to start never plays a moment at its old (full) mixer volume.
                // Checked again a few times a second, not only when it changes: a paused player often has no
                // sound stream at all, and opens a new one (at its own volume) when it starts playing. Set once,
                // that stream played at full volume, straight to the speakers instead of through the game.
                const float v = request.volume;
                const int want = request.playing ? 1 : 0;
                const bool desktop = target == 1 && is_spotify_app(aumid);
                const bool native = desktop && v == kSpotifyQuietVolume;
                // Respect external pauses by default. A matching Play press
                // re-enters the normal mixer-verified start path exactly once.
                // It never bypasses the selected session or its volume guard.
                if(want && phoneResumePending.load()){
                    const auto owner=radio_web::bound.load();
                    const bool web=owner.pid!=0;
                    const bool match=!g_in_helper && target==1 && tenet_id(aumid,web) &&
                        (!web || radio_web::valid(owner));
                    bool ask=false;
                    {
                        std::lock_guard lk(g_mu);
                        if(phoneResumePending.exchange(false)){
                            const auto clock=GetTickCount64();
                            ask=phoneResume.consume(clock,activation,song_id,owner.pid,owner.created,match &&
                                activation==g_selection.current() && !g_quit && g_cmds.empty() &&
                                g_state.current(web,clock) && g_state.target==1 && g_state.found &&
                                !g_state.playing && g_state.song_id==song_id && !g_seek_ms.load() &&
                                radio_web::same_binding(owner,radio_web::bound.load()));
                        }
                    }
                    if(ask){
                        you_paused=false;last_play=0;our_pause_at=play_asked_at=0;
                        L("vice-phone: verified Play intent for %s",web?"YouTube Music":"Spotify");
                    }
                }
                if (!native || !want) mixer_deadline = 0;
                if (pause.release(request, desktop, you_paused)) mixer.release_later();
                SpotifyMixerCheck check;
                const ULONGLONG vnow = GetTickCount64();
                const bool changed_v = std::fabs(v - applied_vol) > 0.004f || unmute_next;
                if (want && (changed_v || vnow >= vol_check_at || last_play!=1)) {
                    applied_vol = v;
                    if (desktop && last_play != 1 && !mixer_deadline) fast_scan_until = vnow + 500;
                    vol_check_at = vnow + (vnow < fast_scan_until ? 15 : 100);
                    const int n = set_mixer_volume(mixer,names,v,unmute_next,native ? &check : nullptr, target==1 && radio_web::session(aumid));
                    pause.verified = native && (pause.verified || check.verified());
                    if (pause.verified) had_native_mixer = true;
                    unmute_next = native && !check.verified();
                    if (!changed_v && n > 0 && !told_new_stream) {
                        told_new_stream = true;
                        L("media: %s opened a new sound stream; it's turned to Custom's volume too", kName[target]);
                    }
                }
                // Commands from the game (next, previous, shuffle).
                std::deque<LONG> cmds;
                {
                    std::lock_guard<std::mutex> lk(g_mu);
                    cmds.swap(g_cmds);
                }
                for (const LONG c : cmds) {
                    if (c == kCmdNext) s.TrySkipNextAsync().get();
                    else if (c == kCmdPrev) s.TrySkipPreviousAsync().get();
                    else if (c == kCmdShuffleOn || c == kCmdShuffleOff) s.TryChangeShuffleActiveAsync(c == kCmdShuffleOn).get();
                    else if (c == kCmdRepeatOff) {
                        rep_on = false;
                        L("media: repeat off");
                    } else if (c >= kCmdRepeatOn) {
                        rep_on = true;
                        rep_left = c - kCmdRepeatOn > 0 ? c - kCmdRepeatOn : -1;
                        rep_song = song_id;
                        rep_jump_at = 0;
                        L("media: %s: repeating this song (%d more time(s), -1 = until stopped)", kName[target], rep_left);
                    }
                }
                // Play / pause with the game, the car and the radio. Picking the source (or Custom becoming heard)
                // starts it; Custom stopping being heard (car radio off, out of range, game paused) pauses it.
                // A pause you make in the player's app while Custom plays it is kept until you press play there.
                // A session that is going away (track change, player closing) can hand back null objects with
                // S_OK. Calling into one is an access violation, which catch (...) doesn't stop: skip this round.
                const auto pb_now = s.GetPlaybackInfo();
                if (!pb_now) {phoneShuffle.reset();continue;}
                phoneShuffle.poll(mgr,s,pb_now,aumid,activation);
                const bool is_playing =
                    pb_now.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                const bool starting = want && last_play != 1 && (!you_paused || last_play == -1);
                const auto ready = native && starting ?
                    check.resume(lower(aumid), last_play == -1 && !had_native_mixer, GetTickCount64(), mixer_deadline) :
                    SpotifyMixerCheck::ready;
                // No delayed Play after a different request arrived while Windows enumerated sessions.
                if (starting && (g_playback.load().packed() != request.packed() ||
                                 activation != g_selection.current() || g_quit)) continue;
                if (ready == SpotifyMixerCheck::stop) {
                    our_pause_at = play_asked_at = 0;
                    last_play = want; // retry only after another deliberate pause/play or source change
                    L("media: Spotify resume skipped: no verified quiet mixer session after 2 s");
                } else if (ready == SpotifyMixerCheck::wait) {
                    // Keep reporting the session to the HUD while Windows reopens it.
                } else if (last_play == -1) {
                    // Just became the source. At game start (not heard yet) whatever plays is left alone.
                    last_play = want;
                    you_paused = false;
                    if (want && !is_playing) s.TryPlayAsync().get();
                } else if (want != last_play) {
                    last_play = want;
                    if (!want) {
                        unmute_next=true;
                        play_asked_at=0;
                        our_pause_at=is_playing && s.TryPauseAsync().get() ? GetTickCount64() : 0;
                    }
                    // Played again soon after Custom paused it: the player may still report playing
                    // (its status lags), so ask it to play anyway, or it stays paused.
                    else if (want && !you_paused && (!is_playing || (our_pause_at && GetTickCount64() - our_pause_at < 3000))) {
                        s.TryPlayAsync().get();
                        play_asked_at = GetTickCount64();
                    }
                } else if (want && !you_paused && !is_playing && our_pause_at && play_asked_at &&
                           activation==g_selection.current() && !g_quit && g_playback.load().playing &&
                           (!native || pause.verified) && GetTickCount64() - our_pause_at < 6000 &&
                           GetTickCount64() - play_asked_at >= 700) {
                    // Asked to play while its own pause was still landing: the player dropped the play. Ask again
                    // (for a few seconds after Custom's pause only: a pause you make in the app is still kept).
                    s.TryPlayAsync().get();
                    play_asked_at = GetTickCount64();
                    L("media: %s: asked to play again (the last play came while it was still pausing)", kName[target]);
                } else if (want && seen_playing && !is_playing && (!our_pause_at || GetTickCount64() - our_pause_at >= 3000)) {
                    // Paused in its app while Custom plays it (not Custom's own pause catching up).
                    you_paused = true;   // you paused it in the app while Custom played it
                }
                if (is_playing) {
                    you_paused = false;
                    // A confirmed resume ends the retry window. Respect an immediate
                    // manual pause, even within the six-second recovery period.
                    if (play_asked_at && (!seen_playing || GetTickCount64()-play_asked_at>=700))
                        our_pause_at = play_asked_at = 0;
                }
                seen_playing = is_playing;
                // Scrubbing.
                const bool isRadioWeb=target==1 && !g_in_helper && radio_web::session(aumid);
                if (const int ms = takeScrub(activation,song_id,isRadioWeb)) {
                    if(isRadioWeb){
                        webScrub.issue(s,activation,song_id,last_key,ms);
                        next_poll=0;
                    }else{
                    const auto tl = s.GetTimelineProperties();
                    const auto pb = s.GetPlaybackInfo();
                    if (!tl || !pb) {
                        L("media: the player has no timeline right now, the scrub is dropped");
                        continue;
                    }
                    const bool is_playing = pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                    auto pos = tl.Position();
                    if (is_playing) pos += winrt::clock::now() - tl.LastUpdatedTime();
                    const double len_s = std::chrono::duration<double>(tl.EndTime() - tl.StartTime()).count();
                    double from_s = std::chrono::duration<double>(pos - tl.StartTime()).count();
                    if (cur_target == 2 && apple_is_app(aumid)) {
                        // The Apple Music app ignores seek requests and reports its new position late:
                        // move its own slider and count from where we sent it for a few seconds.
                        if (seek_hold_until > GetTickCount64())
                            from_s = seek_pos + (is_playing ? (GetTickCount64() - seek_tick) / 1000.0 : 0);
                        const double to_s = std::max(0.0, from_s + ms / 1000.0);
                        if (len_s > 0 && to_s >= len_s && repeating()) restart_song(len_s);
                        else if (len_s > 0 && to_s >= len_s) s.TrySkipNextAsync().get();
                        else if (apple_seek_uia(to_s, len_s)) {
                            seek_pos = to_s;
                            seek_tick = GetTickCount64();
                            seek_hold_until = seek_tick + 3000;
                            next_poll = 0;
                        } else L("media: couldn't move Apple Music's progress slider");
                    } else {
                        auto target = pos + std::chrono::milliseconds(ms);
                        if (target.count() < 0) target = {};
                        if (target >= tl.EndTime() && repeating()) restart_song(len_s);
                        else if (target >= tl.EndTime()) s.TrySkipNextAsync().get();
                        else if (!s.TryChangePlaybackPositionAsync(target.count()).get())
                            L("media: this player doesn't allow scrubbing");
                    }
                    }
                }
            }

            if (!probe.active && target == 1 && !g_in_helper && g_tenet_waiting.load())
                tenet.process(mgr, s, aumid, song_id, activation, !you_paused && seen_playing && last_play == 1);
            // Song info and progress for the wheel (a few times a second).
            double restart_len = 0;
            if (GetTickCount64() >= next_poll) {
                next_poll = GetTickCount64() + 200;
                const auto propsRequest = s.TryGetMediaPropertiesAsync();
                const auto props = propsRequest ? propsRequest.get() : nullptr;
                const auto tl = s.GetTimelineProperties();
                const auto pb = s.GetPlaybackInfo();
                if (!props || !tl || !pb) {
                    if (probe.active) {
                        L("tenet: session gap, missing fresh timeline");
                        tenet.invalidate();
                    }
                    continue;
                }
                const auto sampled = GetTickCount64();
                const bool playing = pb.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
                auto pos = tl.Position();
                const auto updated = playing ? tl.LastUpdatedTime() : TenetPlayer::SourceTime{};
                const auto observed = playing ? winrt::clock::now() : TenetPlayer::SourceTime{};
                if (playing) pos += observed - updated;
                const double duration_s = std::chrono::duration<double>(tl.EndTime() - tl.StartTime()).count();
                std::wstring title{props.Title()}, artist{props.Artist()};
                if (target == 2) apple_clean_artist(artist);
                const int status = (int)pb.PlaybackStatus();
                const bool song_changed = title + L"\n" + artist != last_key;
                if (probe.active && (!unchanged() || !tenet.gap.same_track(tenet.check,
                        s==cur,!song_changed,playing,duration_s))) {
                    L("tenet: session gap, changed track, route, or playback");
                    tenet.invalidate();
                    next_poll=0;
                    continue;
                }
                std::shared_ptr<const std::vector<uint8_t>> art;
                // Follow a late cover without blocking native rewind/sync. Never
                // retain the previous title's picture on a metadata-only change.
                bool update_art=song_changed;
                if(cover_window.due(sampled,song_changed,target==1 && !probe.active && !g_tenet_waiting.load())){
                    art=read_thumbnail(props);
                    // A fast skip can briefly return the last cover under a
                    // new title. Wait one sample to confirm a repeated image.
                    if(song_changed && target==1 && last_art && art && *last_art==*art)art.reset();
                    cover_window.sampled(sampled,bool(art),target==1 && radio_web::session(aumid));
                    if(!song_changed && art && (!last_art || *art!=*last_art))update_art=true;
                    if(update_art)last_art=art;
                }
                if (song_changed || status != last_status) {
                    if (song_changed) ++song_id;
                    last_key = title + L"\n" + artist;
                    last_status = status;
                    static const char* const kStatus[] = {"closed", "opened", "changing", "stopped", "playing", "paused"};
                    L("media: %s reports %s, song '%s', artist '%s', length %.0f s",
                      target==1 && radio_web::session(aumid)?"YouTube Music":kName[target],
                      status >= 0 && status <= 5 ? kStatus[status] : "?", narrow(title).c_str(), narrow(artist).c_str(),
                      duration_s);
                }
                const auto binding = radio_web::bound.load();
                const bool web = radio_web::session(aumid);
                if(web && target==1 && !g_in_helper)
                    webScrub.report(song_id,sampled,playing,std::chrono::duration<double>(pos-tl.StartTime()).count(),
                                    duration_s,updated,observed);
                else webScrub.reset();
                const bool nativePlayer = !g_in_helper && target == 1 && playing && !you_paused &&
                    tenet_native(request) && activation == g_selection.current() && tenet_id(aumid, web) &&
                    web == (binding.pid != 0) && radio_web::same_binding(binding, tenet.binding);
                std::lock_guard<std::mutex> lk(g_mu);
                g_state.tenet_session = nativePlayer ? g_tenet_generation.load() : 0;
                g_state.tenet_sample_ms = nativePlayer ? sampled : 0;
                g_state.tenet_web = nativePlayer && web;
                g_state.player_web=web;
                g_state.metadata_ms=sampled;
                g_state.target = target;
                g_state.found = true;
                // The capturable desktop players: Spotify.exe, Apple Music, and TIDAL (its audio
                // renders in the child TIDALPlayer.exe, inside the captured process tree).
                g_state.desktop_app = (target == 1 && is_spotify_app(aumid)) || (target == 2 && apple_is_app(aumid)) ||
                                      (target == 3 && is_tidal_app(aumid)) || (target == 4 && !media_exe.empty());
                g_state.exe = media_exe;
                g_state.playing = playing;
                g_state.title = narrow(title);
                g_state.artist = narrow(artist);
                g_state.len_s = duration_s > 0 ? duration_s : 0;
                double at_s = std::chrono::duration<double>(pos - tl.StartTime()).count();
                if (target == 2 && seek_hold_until > GetTickCount64()) at_s = seek_pos + (playing ? (GetTickCount64() - seek_tick) / 1000.0 : 0);
                g_state.pos_s = std::clamp(at_s, 0.0, g_state.len_s);
                g_state.song_id = song_id;
                if (update_art) g_state.art = std::move(art);
                if (rep_on && song_id != rep_song) {
                    rep_on = false;
                    L("media: repeat off (another song)");
                } else if (!probe.active && rep_on && playing && g_state.len_s > 3 && at_s >= g_state.len_s - 1.2 &&
                           GetTickCount64() - rep_jump_at > 3000) {
                    restart_len = g_state.len_s;   // about a second before the end: from the start again
                }
                g_state.repeat = rep_on;
                // Publish a receipt only after this poll's position is available
                // under g_mu. The listener can consume it on its next frame.
                tenet.settle(sampled, song_id, nativePlayer, at_s, duration_s, updated, observed);
                probe.refreshed = true;
            }
            if (restart_len > 0) restart_song(restart_len);   // outside the state lock: it waits on the player
        } catch (...) {
            if (probe.active) {
                L("tenet: session gap, fresh observation failed");
                tenet.invalidate();
            }
            // The player closed or is busy; try again next round.
        }
    }
    if(webStarter.id)webStarter.clear(false,mgr);
    apple_window_leave(apple, apple_host);
    LockSetForegroundWindow(LSFW_UNLOCK);
    try {
        if (cur) {
            cur.TryPauseAsync().get();
            Sleep(400);
        }
    } catch (...) {}
    mixer.restore_all();
}


// ---- helper process (rundll32 "<this .asi>",SpotifyHelper <game pid>) ----------------------
// Shared memory: the game writes the wishes and commands, the helper writes the player state.
struct Shared {
    radio_web::Binding web;
    alignas(8) volatile LONG64 phone_until,phone_status;
    volatile LONG activation, seek_ms, shutdown;
    alignas(8) volatile LONG64 playback;
    volatile LONG cmd_w, cmd_r;
    LONG cmds[16];
    volatile LONG state_seq;          // odd while the helper writes the state
    LONG found, playing, desktop_app;
    unsigned song_id;
    double pos_s, len_s;
    char title[256], artist[256];
    volatile LONG log_w;
    char log[16][200];
    volatile ULONGLONG helper_ms;     // helper heartbeat
    LONG target;                      // which app the state belongs to
    LONG repeat;                      // the player repeats the song (issue #57)
    wchar_t exe[64];                  // target 4: the program recorded
    alignas(8) volatile LONG64 phone_shuffle,phone_shuffle_request;
};
Shared* g_shm = nullptr;
HANDLE g_map = nullptr;
void unmap_shared()
{
    if (g_shm) { UnmapViewOfFile(g_shm); g_shm = nullptr; }
    if (g_map) { CloseHandle(g_map); g_map = nullptr; }
}

std::wstring shm_name(DWORD pid) { return L"Local\\GTA6CustomRadio_Spotify_" + std::to_wstring(pid); }

bool map_shared(DWORD pid, bool create)
{
    g_map = create ? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Shared), shm_name(pid).c_str())
                   : OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, shm_name(pid).c_str());
    if (!g_map) return false;
    g_shm = static_cast<Shared*>(MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shared)));
    if (g_shm && create) memset(g_shm, 0, sizeof(Shared));
    if (!g_shm) { unmap_shared(); return false; }
    return true;
}

bool start_helper()
{
    if (!map_shared(GetCurrentProcessId(), true)) return false;
    g_shm->web=radio_web::bound.load();
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&start_helper), &self);
    wchar_t path[MAX_PATH * 2] = {}, sys[MAX_PATH] = {};
    GetModuleFileNameW(self, path, MAX_PATH * 2);
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\rundll32.exe\" \"" + path + L"\",SpotifyHelper " +
                       std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    // Out of the runner's job if it allows that: a runner that ends everything the game started when it closes
    // would end the helper before it turns the player back up (#126). If it doesn't allow it, as before.
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB,
                        nullptr, nullptr, &si, &pi) &&
        !CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        L("spotify: could not start the helper (%lu)", GetLastError());
        unmap_shared();
        return false;
    }
    CloseHandle(pi.hThread);
    L("media: controlling Spotify / Apple Music through a helper process");
    LONG log_r = 0;
    // The controller thread owns the mapping and the process, including teardown. No engine
    // or game thread can dereference a partially initialized or already unmapped bridge.
    while (!g_quit && WaitForSingleObject(pi.hProcess, 30) == WAIT_TIMEOUT) {
        InterlockedExchange64(&g_shm->playback, g_playback.load().packed());
        InterlockedExchange64(&g_shm->phone_until,radio_web::phone_scan_until.load());
        g_phone_shuffle.observed=uint64_t(InterlockedCompareExchange64(&g_shm->phone_shuffle,0,0));
        if(const auto req=g_phone_shuffle.pending.exchange(0))
            InterlockedCompareExchange64(&g_shm->phone_shuffle_request,LONG64(req),0);
        radio_web::phone_sessions.store(InterlockedCompareExchange64(&g_shm->phone_status,0,0));
        InterlockedExchange(&g_shm->activation, static_cast<LONG>((g_selection.current() & 0x7fffffffu) | (radio_web::enabled()?0x80000000u:0u)));
        if (int ms = g_seek_ms.exchange(0)) InterlockedExchangeAdd(&g_shm->seek_ms, ms);
        {
            std::lock_guard<std::mutex> lk(g_mu);
            while (!g_cmds.empty() && g_shm->cmd_w-g_shm->cmd_r<16) {
                g_shm->cmds[g_shm->cmd_w%16] = g_cmds.front();
                g_cmds.pop_front();
                InterlockedIncrement(&g_shm->cmd_w);
            }
            const LONG a = InterlockedCompareExchange(&g_shm->state_seq,0,0);
            if (!(a & 1)) {
                SpotifyState st;
                st.found = g_shm->found != 0;
                st.playing = g_shm->playing != 0;
                st.desktop_app = g_shm->desktop_app != 0;
                st.target = g_shm->target;
                st.exe.assign(g_shm->exe, wcsnlen(g_shm->exe, 63));
                st.song_id = g_shm->song_id;
                st.repeat = g_shm->repeat != 0;
                st.pos_s = g_shm->pos_s;
                st.len_s = g_shm->len_s;
                st.title.assign(g_shm->title, strnlen(g_shm->title,255));
                st.artist.assign(g_shm->artist, strnlen(g_shm->artist,255));
                if (InterlockedCompareExchange(&g_shm->state_seq,0,0)==a) g_state=std::move(st);
            }
        }
        while (log_r < g_shm->log_w) {
            char line[201];
            memcpy(line, g_shm->log[log_r++ % 16], 200);
            line[200] = 0;
            L("%s", line);
        }
    }
    InterlockedExchange(&g_shm->shutdown, 1); // helper pauses, restores the mixer, then exits
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    unmap_shared();
    return true;
}

void helper_log(const char* fmt, ...)
{
    if (!g_shm) return;
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    const LONG i = g_shm->log_w;
    memcpy(g_shm->log[i % 16], buf, sizeof buf);
    InterlockedIncrement(&g_shm->log_w);
}

} // namespace

namespace { bool g_apps_on = false, g_media_app_on = false; }
void spotify_set_available(bool spotify, bool apple, bool tidal)
{
    {
        std::lock_guard<std::mutex> lk(g_service_mu);
        g_apps_on = spotify || apple || tidal;
        g_available = g_apps_on || g_media_app_on;
        g_capture = g_available;   // all of them are captured through the game (process loopback)
    }
    g_service_cv.notify_one();
}
void spotify_set_media_app(bool on)
{
    {
        std::lock_guard<std::mutex> lk(g_service_mu);
        g_media_app_on = on;
        g_available = g_apps_on || g_media_app_on;
        g_capture = g_available;
    }
    g_service_cv.notify_one();
}

namespace {
bool (*g_app_installed_probe)(int) = nullptr;

bool protocol_registered(const wchar_t *protocol)
{
    HKEY key = nullptr;
    const std::wstring path = std::wstring(protocol) + L"\\shell\\open\\command";
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, path.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    RegCloseKey(key);
    return true;
}

bool file_installed(const wchar_t *env_var, const wchar_t *relative)
{
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(env_var, base, MAX_PATH)) return false;
    const DWORD attrs = GetFileAttributesW((std::wstring(base) + L"\\" + relative).c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

// A Microsoft Store app: its per-user data folder %LOCALAPPDATA%\Packages\<family>_<publisher id> is made
// on install. The Store's Spotify registers no spotify: command and has no %APPDATA% exe (issue #62).
bool store_package_installed(const wchar_t *family_prefix)
{
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH)) return false;
    WIN32_FIND_DATAW fd;
    const HANDLE h = FindFirstFileW((std::wstring(base) + L"\\Packages\\" + family_prefix + L"_*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    do found = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0; while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}
} // namespace

bool streaming_app_installed(int target)
{
    if (target == 1 && !g_app_installed_probe && under_wine()) return true;   // a Linux app: only the bridge can see it
    if (g_app_installed_probe) return g_app_installed_probe(target);
    // The desktop installers register their URL protocol; their install folders and the Microsoft Store
    // packages (Spotify's SpotifyAB.SpotifyMusic, TIDAL's WiMPMusic) are checked too.
    if (target == 1)
        return protocol_registered(L"spotify") || file_installed(L"APPDATA", L"Spotify\\Spotify.exe") ||
               store_package_installed(L"SpotifyAB.SpotifyMusic") ||
               file_installed(L"LOCALAPPDATA", L"Programs\\Spotifast\\spotifast.exe");   // Spotifast (#65)
    if (target == 3)
        return protocol_registered(L"tidal") || file_installed(L"LOCALAPPDATA", L"TIDAL\\TIDAL.exe") ||
               store_package_installed(L"WiMPMusic.27241E05630EA");
    return false;
}

void set_app_installed_probe(bool (*probe)(int)) { g_app_installed_probe = probe; }

void spotify_set_tidal_launch(bool launch) { g_selection.tidal_preferences("auto", launch); }

void spotify_set_preferences(const std::string& player, bool launch) { g_selection.preferences(player, launch); }

void spotify_set_apple_preferences(const std::string& player, bool launch)
{
    g_selection.apple_preferences(player, launch);
}

void spotify_start(LogFn log, const SpotifyConfig& cfg)
{
    if (g_service.joinable()) return;
    g_log = log;
    g_selection.preferences(cfg.player, cfg.launch);
    g_selection.apple_preferences(cfg.apple_player, cfg.apple_launch);
    g_selection.tidal_preferences("auto", cfg.tidal_launch);   // TIDAL: app only (no player choice)
    g_stopping = false;
    // Serialize potentially slow OS startup/teardown away from the tick, including rapid
    // off/on edits. Apple can retain its controller while only Spotify capture stops.
    g_service = std::thread([] {
        std::thread controller;
        bool capture = false;
        for (;;) {
            std::unique_lock<std::mutex> lk(g_service_mu);
            g_service_cv.wait(lk, [&] {
                return g_stopping || g_available != controller.joinable() || g_capture != capture;
            });
            const bool stopping=g_stopping, media=!stopping && g_available, cap=!stopping && g_capture;
            lk.unlock();
            if (!media && controller.joinable()) {
                g_quit = true;
                controller.join();
                std::lock_guard<std::mutex> state(g_mu);
                g_state = {};
                g_cmds.clear();
                g_tenet_waiting = false;
                ++g_tenet_generation;
                g_phone_shuffle.clear();
                g_seek_ms = 0;
            }
            if (cap != capture) {
                if (cap) spotcap_start(g_log); else spotcap_stop();
                capture=cap;
            }
            if (media && !controller.joinable()) { g_quit=false; controller=std::thread(run); }
            if (stopping) return;
        }
    });
}

void spotify_window_closed() { g_quit=true; }

void spotify_stop()
{
    {
        std::lock_guard<std::mutex> lk(g_service_mu);
        g_stopping = true;
    }
    g_service_cv.notify_one();
    if (g_service.joinable()) g_service.join();
    g_selection.select(0);
}

void spotify_set_active(int target) { g_selection.select(target); }
void spotify_set_playback(bool playing, float volume) {
    const SpotifyPlayback v{playing ? 1u : 0u, volume};
    if (tenet_native(g_playback.exchange(v)) != tenet_native(v)) ++g_tenet_generation;
}
void spotify_next() { queue(kCmdNext); }
void spotify_prev() { queue(kCmdPrev); }
void spotify_phone_cancel_resume(){phoneResumePending=false;}
void spotify_phone_resume(const SpotifyState& expected){
    std::lock_guard lk(g_mu);
    phoneResumePending=false;
    const auto selection=g_selection.current();
    const auto owner=radio_web::bound.load();
    const bool web=owner.pid!=0;
    const auto now=GetTickCount64();
    if(g_in_helper || g_quit || !expected.song_id || !expected.metadata_ms || !g_state.metadata_ms ||
       SpotifySelection::target(selection)!=1 || expected.target!=1 || g_state.target!=1 ||
       !expected.found || !g_state.found || expected.playing || g_state.playing ||
       !expected.current(web,now) || !g_state.current(web,now) || expected.song_id!=g_state.song_id ||
       !g_cmds.empty() || g_seek_ms.load() || g_tenet_waiting.load())return;
    phoneResume={selection,g_state.song_id,owner.pid,owner.created,now};
    phoneResumePending=true;
}
void spotify_seek_by(int ms) {
    if(!ms)return;
    ++g_tenet_generation;
    std::lock_guard lk(g_mu);
    const auto binding=radio_web::bound.load();
    const auto selection=g_selection.current();
    const auto now=GetTickCount64();
    const bool web=SpotifySelection::target(selection)==1 && binding.pid && !g_in_helper;
    if(web && (!g_state.found || g_state.target!=1 || !g_state.current(true,now) || !g_state.song_id))
        return;
    if(g_seek_ms.load() && (scrubTicket.source!=selection || scrubTicket.song!=g_state.song_id ||
        (web && !radio_web::same_binding(scrubTicket.owner,binding))))g_seek_ms=0;
    scrubTicket={selection,g_state.song_id,now,web ? binding : radio_web::Binding{}};
    g_seek_ms += ms;
}
bool spotify_tenet_seek(const SpotifyState& expected, int position_ms, unsigned serial) {
    std::unique_lock<std::mutex> lk(g_mu, std::try_to_lock);
    if (!lk || g_receipt_probe.load() || g_in_helper || g_quit || g_seek_ms.load() || !g_cmds.empty() ||
        !tenet_native(g_playback.load())) return false;
    if (!tenet_media::prepare(g_tenet_request, expected, g_state, position_ms, GetTickCount64(),
                              g_selection.current(), g_tenet_generation.load(), radio_web::enabled())) return false;
    g_tenet_request.serial = serial;
    g_tenet_waiting = true;
    return true;
}
int spotify_phone_shuffle(bool youtube){
    if(youtube!=radio_web::enabled() || GetTickCount64()>=radio_web::phone_scan_until.load())return -1;
    return PhoneShuffle::value(g_phone_shuffle.observed.load(),shuffle_key(),GetTickCount());
}
bool spotify_phone_set_shuffle(bool youtube,bool on){
    const auto tag=PhoneShuffle::key(g_selection.current(),youtube);
    if(youtube!=radio_web::enabled() || GetTickCount64()>=radio_web::phone_scan_until.load())return false;
    return g_phone_shuffle.request(tag,GetTickCount(),on);
}
void spotify_set_shuffle(bool on) { queue(on ? kCmdShuffleOn : kCmdShuffleOff); }
void spotify_repeat(bool on, int times) { queue(on ? kCmdRepeatOn + std::clamp(times, 0, 99) : kCmdRepeatOff); }

SpotifyState spotify_state()
{
    std::lock_guard<std::mutex> lk(g_mu);
    return g_state;
}

} // namespace fm

// Entry point of the helper process: rundll32 "<plugin>.asi",SpotifyHelper <game pid>.
// It runs the same controller and mirrors everything through the shared memory; it ends with the game.
extern "C" __declspec(dllexport) void CALLBACK SpotifyHelperW(HWND, HINSTANCE, LPWSTR args, int)
{
    using namespace fm;
    const DWORD pid = wcstoul(args, nullptr, 10);
    HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!game) return;
    if (!map_shared(pid, false)) { CloseHandle(game); return; }
    uint32_t previous_word=0;
    radio_web::bound.store(g_shm->web);
    g_in_helper = true;
    g_log = &helper_log;
    g_quit = false;
    std::thread worker(run);
    LONG cmd_r = 0;
    while (!InterlockedCompareExchange(&g_shm->shutdown,0,0) && WaitForSingleObject(game, 30) == WAIT_TIMEOUT) {
        g_shm->helper_ms = GetTickCount64();
        const uint32_t word=static_cast<uint32_t>(InterlockedCompareExchange(&g_shm->activation,0,0));
        if (word!=previous_word) {
            radio_web::bound.store(radio_web::resolve((word & 0x80000000u)!=0));
            previous_word=word;
            g_selection.receive(word);
        }
        radio_web::phone_scan_until.store(InterlockedCompareExchange64(&g_shm->phone_until,0,0));
        InterlockedExchange64(&g_shm->phone_shuffle,LONG64(g_phone_shuffle.observed.load()));
        if(const auto req=InterlockedExchange64(&g_shm->phone_shuffle_request,0))
            g_phone_shuffle.pending=uint64_t(req);
        InterlockedExchange64(&g_shm->phone_status,radio_web::phone_sessions.load());
        g_playback.store(SpotifyPlayback::unpack(InterlockedCompareExchange64(&g_shm->playback,0,0)));
        if (const LONG ms = InterlockedExchange(&g_shm->seek_ms, 0)) g_seek_ms += ms;
        while (cmd_r < g_shm->cmd_w) {
            const LONG c = g_shm->cmds[cmd_r % 16];
            ++cmd_r;
            queue(c);
        }
        InterlockedExchange(&g_shm->cmd_r,cmd_r);
        SpotifyState st;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            st = g_state;
        }
        InterlockedIncrement(&g_shm->state_seq);
        g_shm->found = st.found;
        g_shm->desktop_app = st.desktop_app;
        g_shm->playing = st.playing;
        g_shm->song_id = st.song_id;
        g_shm->repeat = st.repeat;
        g_shm->target = st.target;
        wcsncpy(g_shm->exe, st.exe.c_str(), 63);
        g_shm->exe[63] = 0;
        g_shm->pos_s = st.pos_s;
        g_shm->len_s = st.len_s;
        strncpy(g_shm->title, st.title.c_str(), 255);
        g_shm->title[255] = 0;
        strncpy(g_shm->artist, st.artist.c_str(), 255);
        g_shm->artist[255] = 0;
        InterlockedIncrement(&g_shm->state_seq);
    }
    // run() pauses the player and restores the mixer before returning.
    g_quit = true;
    worker.join();
    unmap_shared();
    CloseHandle(game);
}

namespace fm {

} // namespace fm
