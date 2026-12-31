#include "video.cpp"
#include <cassert>
using Mat = std::array<float,12>;
static Mat make_world(float x,float y,float z,float theta, float scale=1.f, float handed=1.f) {
    float c=cosf(theta)*scale, s=sinf(theta)*scale;
    return {handed*c,-s,0,x, handed*s,c,0,y, 0,0,scale,z};
}
static Mat camera(float x, float y, float z, float theta) {
    float c=cosf(theta), s=sinf(theta);
    return {c,0,-s,x, 0,1,0,y, s,0,c,z};
}
static void push_matrix(const Mat& m, uint32_t name=0, uint16_t addr=0) {
    std::vector<uint8_t> b;
    auto emit=[&](auto arg){
        auto p=(uint8_t*)&arg; b.insert(b.end(),p,p+sizeof arg);
    };
    if(name){
        emit(uint8_t(VC_XFTAG)); emit(name);
        emit(uint8_t(VC_XF)); emit(addr); emit(uint16_t(12));
    } else emit(uint8_t(VC_VIEW));
    for(float v:m) emit(v);
    exec_bytes(b.data(), b.size());
    if(!name) return;
    if (!mid_mode) {
        assert(!std::memcmp(m.data(),xf+addr,48));
        return;
    }
    assert(!std::memcmp(m.data(),xf_real+addr,48));
    printf("%04u %08x %02x %d %d %llu",unsigned(cnt.frames),name,unsigned(addr),int(view_ok),int(leapt),
           (unsigned long long)((row_prev_ok>>(addr/4))&7));
    for(unsigned i=0;i<12;++i){
        assert(std::isfinite(f32(xf[addr+i])));
        printf(" %08x",xf[addr+i]);
    }
    puts("");
}
static void test_frame(int frame,int scenario,Mat cam) {
    if (scenario!=4) push_matrix(cam);
    int n=0;
    auto position=[&](int id, Mat world) {
        Mat obj;
        aff_mul(cam.data(),world.data(),obj.data());
        push_matrix(obj,0xA0500001u+4*id,12*(n++%10));
    };
    // Culled visible lists of the same shape, repeated passes, short jumps,
    // changes of order, entrance and disappearance at the same tick.
    const float a=frame*.083f, t=frame<5 ? 0.f : a;
    float step=(frame%6<3 ? -1.f : 1.f);
    position(1,make_world(0,0,-3,0));
    position(2,make_world(.95f*step,0,-3,0));
    position(3,make_world(2.3f*step,.1f,-18,0));
    position(4,make_world(-.075f*step,.1f,-6,(frame/5%2)*1.57079633f));
    position(5,make_world(0,0,-3,(frame/5%2)*1.57079633f));
    position(6,make_world(2,2,-17,.1f*t,.8f,-1));
    position(7,make_world(1.3f*std::sin(a),5,-8,1.2f*std::sin(t)));
    position(8,make_world(10000+std::cos(a),0,-42,.2f*t));
    if(frame%9!=0)position(9,make_world(0,.3f,-2,t,frame%5 ? 1.f : 0.f));
    for(int i=0;i<2+(frame%2);++i)
        position(10,make_world(6.25f*std::sin(t),-.03f,-5,t));
    for(int i=0;i<2;++i) {
        int idx=i^(frame%2);
        position(11,make_world(.15f*idx,0,-5,.45f*i + .08f*t));
        position(12,make_world(0,0,-5,.8f*idx+.1f*t));
        if(frame%4==0&&i==1)position(12,make_world(0,0,-5,.8f*idx+.1f*t));
    }
    for(int i=0;i<5+(frame%3);++i){
        int idx=(frame%2? i:5-i);
        position(13,make_world(1.5f*idx,1.f,-3.f,.33f*idx));
    }
    for(int i=0;i<20+(frame%7);++i){
        int idx=(i+frame/5)%25;
        position(14,make_world(.3f*idx,.7f,-20,.2f*idx,.1f));
    }
    for(int i=0;i<66+(frame%3);++i){
        int idx=(i+frame/5)%70;
        position(15,make_world(.02f*idx,.7f,-4,.02f*idx,1.f));
    }
    if(scenario==3&&frame%3){
        cam = camera(-.1f,0,-1,.1f*a);
        push_matrix(cam);
        position(1,make_world(0,0,-4,0));
        position(17,make_world(.1f,.3f,-7,.2f*t));
    }
}
int main(){
    opt.interpolate=true;
#if TEST_BUILD>=34
    tls_refine_motion=false;
#endif
#if TEST_BUILD==35
    tls_classic_motion=true;
#endif
    mid_at(.5f);
    xf[0x1026]=0;
    for(int scenario=0;scenario<5;++scenario){
        tags.clear();std::fill(tag_slots.begin(),tag_slots.end(),TagSlot{});
        views_cur.clear();views_prev.clear();cam_ok=false;
        for(int f=0;f<96;++f) {
            ++cnt.frames;
            float a=f*.05f;
            Mat v = scenario==0 ? camera(0,0,0,0) :
                    scenario==1 ? camera(.02f*f,0,-.25f,0) :
                    scenario==2 ? camera(-1024+.1f*std::sin(a),.01f,0,0) :
                                  camera(.15f*std::cos(a),.02f*f,-2,.3f*std::sin(a));
            mid_mode=false;
            test_frame(f,scenario,v);
            bool cut=f==41||f==72;
            if(f&&!cut) {
                mid_mode=true; ++mid_gen; view_idx=0; view_ok=false; leapt=false; row_prev_ok=post_prev_ok=0;
                if(scenario==3){
                    Mat iv;
                    assert(aff_inv(views_prev[0].data(),iv.data()));
                    aff_mul(v.data(),iv.data(),cam_inv);
                    cam_ok=true;
                }
                test_frame(f,scenario,v);
                mid_mode=false;
            }
            for(auto it=tags.begin();it!=tags.end();){
                auto& r=it->second; advance_tag(r,cut);
                if (r.prev.empty())it=tags.erase(it);else ++it;
            }
            std::fill(tag_slots.begin(), tag_slots.end(),TagSlot{});
            views_prev.swap(views_cur);views_cur.clear();
        }
    }
}
