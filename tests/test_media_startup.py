"""Run production music startup/search and both player admission paths offline."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'main/apps/netease/app_netease.cc').read_text()


def function(signature):
    start = source.index(signature)
    opening = source.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        if source[end] == '{':
            depth += 1
        elif source[end] == '}':
            depth -= 1
        end += 1
    return source[start:end]


code = r'''
#include "apps/netease/netease_model.h"
#include "apps/netease/netease_catalog.h"
#include "apps/netease/netease_voice_cache.h"
#include <cassert>
#include <cinttypes>
#include <string>
#include <utility>
#undef ESP_LOGI
#define ESP_LOGI(...) ((void)0)
using namespace netease;
enum class Cmd {Boot,BackHome};
static char cookie[kCookieBytes];static char *s_cookie=cookie;
static uint64_t s_uid;
static bool s_lists_pending;
static std::atomic<bool> s_browse_cancel{false};
static voice_intent::Request *s_intent;
static std::string saved_cookie="valid";
static bool cancelled,queued;
static unsigned accounts,lists,searches,plays,forgot;
static Result account_result=Result::Ok,search_result=Result::Ok;
static VoiceSearchCache cache{};
static int64_t now=1000000;
static int s_queue;
Model &netease::model(){static Model m{};return m;}
struct Guard {bool ok=true;};
static bool browse_cancelled(){return cancelled;}
static void show_message(const char*,bool,Cmd=Cmd::Boot){}
static const char *network_text(Result){return "error";}
static void load_device_id(){}
static bool wait_wifi(){return !cancelled;}
static std::string store_get_string(const char*,const char*,const char*){return saved_cookie;}
static bool store_set_string(const char*,const char*,const char*){return true;}
static bool store_erase(const char*,const char*){return true;}
static constexpr const char *kNs="netease";
static unsigned uxQueueMessagesWaiting(int){return queued;}
static uint32_t esp_random(){return 0;}
static void play_from(unsigned index){assert(index==0);++plays;}
static void forget_login(){++forgot;s_cookie[0]=0;s_uid=0;model().logged_in=false;}
Result netease::account(const char*,uint64_t*uid,char*nick,size_t cap,Cancelled){
 ++accounts;*uid=12;std::snprintf(nick,cap,"user");return account_result;
}
Result netease::user_playlists(const char*,uint64_t,Playlist*out,size_t,size_t*n,Playlist*fav,Cancelled){
 ++lists;*n=1;out[0]={};out[0].id=88;fav->id=99;return Result::Ok;
}
Result netease::search_songs(const char*,Song*out,uint64_t*ids,size_t,size_t*n,Cancelled){
 ++searches;*n=2;out[0]={};out[1]={};out[0].id=ids[0]=11;out[1].id=ids[1]=22;return search_result;
}
static bool take_voice_search(const char*q,Song*out,uint64_t*ids,size_t cap,size_t*n){
 return cache.take(q,out,ids,cap,n,now,false);
}
'''
code += '\n'.join(function(s) for s in (
    'void load_lists(', 'bool finish_login(', 'void boot()',
    'void shuffle_tracks(', 'void play_search('))
back_start = source.index('    case Cmd::BackHome: {')
back_end = source.index('    case Cmd::OpenList:', back_start)
code += '\nstatic void back_home(){switch(Cmd::BackHome){' + source[back_start:back_end] + 'default:break;}}\n'
code += r'''
static void reset(){
 model()={};model().open_list=-1;cancelled=queued=false;
 accounts=lists=searches=plays=forgot=0;cache={};s_intent=nullptr;s_lists_pending=false;
 account_result=search_result=Result::Ok;saved_cookie="valid";now=1000000;
}
int main(){
 reset();boot();assert(accounts==1&&lists==1&&model().logged_in);
 voice_intent::Request request{};
 for(auto type:{voice_intent::Source::Search,voice_intent::Source::Daily}){
  reset();request.source=type;s_intent=&request;boot();
  assert(accounts==1&&lists==0&&model().logged_in&&model().list_count==kHomeEntries);
  assert(model().page_id==Page::Lists);
  assert(s_lists_pending);back_home();assert(lists==1&&!s_lists_pending&&model().lists[0].id==99);
  back_home();assert(lists==1);
 }
 reset();request.source=voice_intent::Source::Favorites;s_intent=&request;boot();
 assert(accounts==1&&lists==1&&model().lists[0].id==99);
 reset();request.source=voice_intent::Source::Search;s_intent=&request;
 account_result=Result::Api;boot();assert(accounts==1&&lists==0&&forgot==1&&!model().logged_in);
 reset();s_intent=&request;account_result=Result::Network;boot();
 assert(accounts==1&&lists==0&&model().page_id!=Page::Lists&&!forgot);
 reset();saved_cookie="";s_intent=&request;boot();assert(!accounts&&!lists);
 Song offered[2]{};offered[0].id=11;offered[1].id=22;
 std::snprintf(offered[1].name,sizeof(offered[1].name),"chosen");
 reset();cache.save("query",offered,2,now);play_search("query",22,false);
 assert(!searches&&plays==1&&model().ids[0]==22&&model().page_count==2);
 assert(!std::strcmp(model().page[0].name,"chosen"));
 play_search("query",22,false);assert(searches==1&&plays==2); // consumed cache -> normal search
 reset();cache.save("query",offered,2,now);now+=46000000;play_search("query",22,false);
 assert(searches==1&&plays==1);
 reset();cache.save("query",offered,2,now);play_search("query",77,true);
 assert(!searches&&plays==1&&model().ids[0]==77&&model().page[0].id==77);
 reset();search_result=Result::Network;play_search("query",22,false);assert(searches==1&&!plays);
 reset();queued=true;cache.save("query",offered,2,now);play_search("query",22,false);assert(!plays);
 reset();cancelled=true;cache.save("query",offered,2,now);play_search("query",22,false);assert(!plays);
 puts("Music startup: account validation retained, library requests skipped only when unused; cached chosen-song queue, expiry/network/key/cancel fallback PASS");
}
'''

# Exercise the production gates with paced HTTP arrivals and a virtual clock.
gates = r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#define pdMS_TO_TICKS(x) (x)
struct Buffer {std::size_t bytes;std::size_t available(){return bytes;}};
struct Reader {std::atomic<bool> finished;Buffer buffer;};
static Reader *active;
static unsigned waits;
static size_t arrival_limit = SIZE_MAX;
static int64_t esp_timer_get_time(){return waits * 10000LL;}
static void vTaskDelay(unsigned ms){
    assert(ms == 10 && ++waits <= 220);
    active->buffer.bytes = std::min(arrival_limit, active->buffer.bytes + 4096);
}
'''
for name, path, marker in (
    ('music', 'main/apps/netease/netease_player.cc', '        if (buffering) s_buffering'),
    ('radio', 'main/apps/radio/radio_player.cc', '            buffering = false;'),
):
    player = (root / path).read_text()
    start = player.index('const bool finished = reader.finished.load')
    end = player.index(marker, start)
    args = 'size_t bytes, bool finished'
    if name == 'radio':
        gates += player[player.index('constexpr std::size_t kPsramFifoBytes'):player.index('static_assert(kStartBytes')]
        args += ', size_t capacity, unsigned refills = 0, bool hls = false'
    gates += f'bool {name}({args}) {{Reader reader{{finished,{{bytes}}}}; active=&reader; waits=0;'
    if name == 'radio':
        gates += 'int64_t refill_until = 0; const auto start_bytes = !hls && capacity == kPsramFifoBytes ? kDirectStartBytes : kStartBytes;'
    else:
        gates += 'constexpr size_t capacity = 16384;'
    gates += 'bool buffering = true; while (true) {'
    gates += player[start:end] + 'return true;}return false;}\n'
gates += r'''
int main() {
    for (size_t bytes : {0u, 4096u, 8192u}) {
        const size_t start_waits = (8192 - bytes) / 4096;
        assert(music(bytes, false) && waits == start_waits);
        assert(radio(bytes, false, 16 * 1024) && waits == start_waits);
        assert(radio(bytes, false, kPsramFifoBytes, 0, true) && waits == start_waits);
        assert(radio(bytes, false, kPsramFifoBytes) && waits == (64 * 1024 - bytes) / 4096);
    }
    assert(music(1024, true) && waits == 0);
    assert(!music(0, true) && waits == 0);
    assert(radio(1024, true, kPsramFifoBytes, 1) && waits == 0);
    assert(!radio(0, true, kPsramFifoBytes) && waits == 0);
    assert(radio(0, false, 16 * 1024, 1) && waits == 2);
    assert(radio(0, false, kPsramFifoBytes, 1) && waits == 24);
    arrival_limit = 64 * 1024;
    assert(radio(0, false, kPsramFifoBytes, 1) && waits == 216);
    puts("Media buffer gates: direct startup, HLS and fallback, burst refill, timed refill, EOF PASS");
}
'''
with tempfile.TemporaryDirectory(prefix='passport-media-startup-') as temporary:
    for name, text in (('music', code), ('gates', gates)):
        src = Path(temporary) / (name + '.cc')
        exe = src.with_suffix('')
        src.write_text(text)
        subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-variable', '-fsanitize=address,undefined', '-g',
                        '-Itests/registry_mocks', '-Imain', '-Icomponents/bsp/include', str(src), '-o', str(exe)], cwd=root, check=True)
        subprocess.run([str(exe)], cwd=root, check=True)
