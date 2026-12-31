// Inside world::ui. One outstanding UI image. Only the producer touches
// the game device. The consumer returns the slot after the D3D11 read event.
enum class Foreground { none, compass, bow, rod };
struct Drawing { Foreground kind=Foreground::none; bool selector=false; float early=0; };
struct Channel {
    enum State { idle, ready, failedCopy };
    std::atomic<State> state{idle};
    std::atomic<unsigned> generation{0}; // odd while the menu owns the screen
    std::atomic<bool> blocked{false};
    Slot slot;
    DWORD queued=0;
    LONGLONG capturedAt=0,action=0,offeredAt=0;
    bool pointerChanged() const {
        return interactive && controls::pointerStamp.load()!=action;
    }
    Drawing drawingInfo{};
    bool modal=false,binocular=false,bow=false;
    unsigned role=0,serial=0, transfers=0, rejected=0;
#ifdef EIDOLON_CONTROLS
    bool interactive=false;
    unsigned openingFrames=0;
    DWORD titleOpened=0;
#endif
    Timing closed,open,captured,enqueue;
    double ms=0;

    void visible(bool value,bool pointer=false) {
#ifdef EIDOLON_CONTROLS
        if(value && (generation.load()&1) && interactive!=pointer) {
            ++generation; // invalidate in-flight HUD image and re-anchor the movie
            openingFrames=0;
        }
        interactive=value && pointer;
#endif
        if (bool(generation.load()&1)!=value) ++generation;
#ifdef EIDOLON_CONTROLS
        // Let WinDrv initialize the real movie cursor after creation.
        // Never wait indefinitely for a pad or for foreground ownership.
        // WinDrv may still be discovering slot zero at launch. Let the
        // centered GFx draw reach the renderer before the first offer.
        // A mouse-only title must still appear without a connected pad.
        if (!value) { openingFrames=0; titleOpened=0; }
        else if (controls::atTitle && !controls::titleCentered &&
                 (!titleOpened || GetTickCount()-titleOpened<1000)) {
            if (!titleOpened) titleOpened=GetTickCount();
            openingFrames=2;
        }
        else if (openingFrames<5) ++openingFrames;
        controls::centerGeneration=interactive && openingFrames>=2 && !blocked ? generation.load() : 0;
        controls::menuGeneration=interactive?generation.load():0;
#endif
    }
    void offer(IDirect3DDevice9* d) {
        const auto start=tracking::tick();
        auto* image=layer.Get();
        const auto w=extent::transferW(),h=extent::outH();
        if(extent::smallPanel()){
            // This is after EndScene. Use the completed stock layer and exclude both side margins.
            const LONG crop=LONG(extent::inset)+(extent::inset && extent::panelWidth<w);
            RECT movie{crop,0,LONG(eyeWidth)-crop,LONG(height)};
            if((!reduced && (!slot.ok(d->CreateTexture(w,h,1,D3DUSAGE_RENDERTARGET,sourceFormat,D3DPOOL_DEFAULT,&reduced,nullptr),"panel texture") ||
                   !slot.ok(reduced->GetSurfaceLevel(0,&small),"panel level"))) ||
               !slot.ok(d->StretchRect(surface.Get(),&movie,small.Get(),nullptr,D3DTEXF_LINEAR),"movie reduction")){
                state=failedCopy;return;
            }
            image=reduced.Get();
        }
        ComPtr<On12> on;
        if (!slot.ok(d->QueryInterface(interopId,reinterpret_cast<void**>(on.GetAddressOf())),"UI interop") ||
            (!slot.gpu && !slot.create(on.Get(),nullptr,w,h)) ||
            !slot.gpu) {
            state=failedCopy;return;
        }
        if(!slot.capture(on.Get(),image,w,h)) {
            state=failedCopy;
            return;
        }
        ++transfers;
        serial=generation.load();
        queued=GetTickCount();
        offeredAt=tracking::tick();
        enqueue.add((tracking::tick()-start)*ms);
        state=ready;
    }
};
// Access under gate, disconnected before worker shutdown.
inline Channel* channel=nullptr;
inline unsigned shaderBits=0;
inline unsigned offscreen=0,multi=0, mismatch=0, stateRejects=0, rejectedBlit=0, highWater=0;
inline DWORD lastReason=0;
inline unsigned drawGeneration=0,drawScreen=0;
inline bool redirect=false;
inline LONGLONG drawTicks=0;
struct MeasureDraw {
    LONGLONG start=tracking::tick();
    ~MeasureDraw() { drawTicks+=tracking::tick()-start; }
};
inline void begin() {
    active=armed();
    redirect=failed=composited=false;
    lastReason=0; shaderBits=blits=right=left=0;
    drawTicks=0;
}
// Two glyph shaders from the stock movie use the same L8 atlas. The HUD
// and cursor-only shader can leave an old atlas bound, so check both.
inline void observeShader(IDirect3DDevice9* d) {
    ComPtr<IDirect3DBaseTexture9> texture;
    D3DSURFACE_DESC desc{};
    if (FAILED(d->GetTexture(0,&texture))) return;
    const bool vectorText=!texture;
    if (!vectorText && (!texture || texture->GetType()!=D3DRTYPE_TEXTURE ||
        FAILED(static_cast<IDirect3DTexture9*>(texture.Get())->GetLevelDesc(0,&desc)) ||
        desc.Format!=D3DFMT_L8 || desc.Width!=1024 || desc.Height!=1024 ||
        (desc.Usage&D3DUSAGE_RENDERTARGET))) return;
    ComPtr<IDirect3DPixelShader9> shader;
    DWORD words[92];
    UINT size=sizeof(words);
    if (FAILED(d->GetPixelShader(&shader)) || !shader || FAILED(shader->GetFunction(nullptr,&size)) ||
        (size!=368 && size!=360 && !(vectorText && size==304)) || FAILED(shader->GetFunction(words,&size))) return;
    unsigned hash=2166136261u;
    for (unsigned i=0;i<size/4;i++) hash=(hash^words[i])*16777619u;
    // At 3240 rows the stock movie tessellates the labels instead of
    // sampling L8 glyphs. Require both untextured shaders in the same pass.
    if (vectorText) {
        if (size==304 && hash==0x0c2c1229) shaderBits|=4;
        if (size==360 && hash==0xf7ddc1aa) shaderBits|=8;
        return;
    }
    if (size==368 && hash==0x0f54b958) shaderBits|=1;
    if (size==360 && hash==0xf7ddc1aa) shaderBits|=2;
}
inline bool toolSelector(const UINT* p){
    return ((p[0]==1824 && p[1]==432 && p[2]==30) ||
            (p[0]==2007 && p[1]==963 && p[2]==318)) && p[3]==1152 && p[4]==336;
}
// Keep the short, exact backing only at its historically verified offsets.
inline bool bookBacking(const UINT* p){
    return p[0]==1998 && p[1]==126 && p[2]==40 && p[3]==733;
}
// Scaleform retessellates the page artwork. Identify its ordered groups:
// large backing, two small draws ending in 40, two groups led by their
// largest mesh, and a matching pair of smaller draws. Inspect only this
// completed batch. The original eight-draw observation can be truncated.
inline bool hasBook(const UINT* p,unsigned n){
    for(unsigned i=0;i+8<=n;++i){
        const auto* b=p+i;
        if(b[2]!=40)continue;
        if(bookBacking(b) && b[4]==362 && b[5]==394 && b[6]==330 && b[7]==1398)return true;
        if(n-i>=13 && b[0]>b[7] && b[7]>b[3] && b[1]>40 && b[1]<b[3] &&
           b[4]>b[1] && b[4]<b[3] && b[5]>b[1] && b[5]<b[3] &&
           b[6]>b[1] && b[6]<b[3] && b[8]>b[1] && b[8]<b[9] &&
           b[9]<b[7] && b[10]<b[7] && b[10]>b[11] && b[11]>40 && b[11]==b[12])return true;
    }
    return false;
}
inline bool pauseMovie(const UINT* p,unsigned n){
    if(n<3 || n>5 || p[n-1]!=72)return false;
    // Labels are either atlas glyphs or tessellated paths. Use the same
    // shader pair the menu pass requires once the game reports pause.
    if(n==5 && p[0]==1109 && p[1]==1066 && p[2]==1129 && p[3]==274)return true;
    if((shaderBits&3)!=3 && (shaderBits&12)!=12)return false;
    if(n==3)return p[0]==62 && p[1]>72;
    if(n==4)return p[0]==30 && p[1]>72 && p[2]>72;
    return p[3]>72 && p[0]>p[3] && p[1]>p[3] && p[2]>p[3];
}
inline bool singleStatus(const UINT* p){
    return p[0]==190 && p[1]>190 && p[2]>0 && p[2]<190;
}
inline unsigned indicators(const UINT* p,unsigned n){
    if(n<3 || p[0]!=190)return 0;
    if(singleStatus(p))return 3;
    if(n>=5 && p[2]==190 && p[1]>190 && p[3]>p[1] && p[4]>0 && p[4]<p[1])return 5;
    return 0;
}
inline bool noticeText(const UINT* p,unsigned n){
    if(n==2)return p[0]==26 && p[1]==26;
    return n==3 && p[0]==26 && p[1]!=0 && (p[2]==232 || ((shaderBits&5) && p[2]>26));
}
// Consume the entire field image. A matching prefix with any remaining
// inventory or pause draws must stay on its panel.
inline unsigned fieldReturn(unsigned c,const UINT* p,unsigned n){
    if(n>=3 && p[0]==48 && noticeText(p+1,n-1))return rain::fieldView;
    unsigned i=c==rain::inventory && n>=5 && toolSelector(p)?5:0;
    if(i && n==i)return rain::fieldView;
    const bool prompt=!i && n>=3 && p[0]==24 && p[1]!=0 && p[2]>24;
    if(prompt)i=3;
    else if(i<n && p[i]==48)++i;
    else return c;
    if(prompt && i==n)return rain::tooltip;
    const auto status=indicators(p+i,n-i);
    if(!status)return c;
    i+=status;
    if(i!=n && !noticeText(p+i,n-i))return c;
    return prompt?rain::tooltip:rain::fieldView;
}
inline bool shortBook(const UINT* p,unsigned n){
    unsigned i=n>=5 && toolSelector(p)?5:0;
    if(i<n && p[i]==48){
        ++i;
        if(n-i>=3 && p[i]==190 && p[i+1]==666 && p[i+2]==136)i+=3;
        else if(n-i>=5 && p[i]==190 && p[i+1]==732 && p[i+2]==190 && p[i+3]==1174 && p[i+4]==337)i+=5;
        else if(i!=1)return false;
        else if(n>=8 && noticeText(p+i,3))i+=3;
    }
    return n-i>=4 && bookBacking(p+i);
}
inline unsigned movieRole(unsigned c){
    if(c==rain::inventory || c==rain::startMenu)return fieldReturn(c,triangles,right);
    if(c!=rain::fieldView && c!=rain::tooltip)return c;
    if(pauseMovie(triangles,right))return rain::startMenu;
    if(hasBook(triangles,right) || shortBook(triangles,right))return rain::inventory;
    return c;
}
inline bool pointerMovie(unsigned c){
    return controls::atTitle || c==rain::inventory || c==rain::sleeping || c==rain::startMenu ||
        (c==rain::unknown && ((shaderBits&3)==3 || (shaderBits&12)==12));
}
inline bool matchesMenu() {
    // Modal text can be glyphs or tessellated paths. The prompt movie
    // may have just one glyph shader, and never owns the left stick.
    auto c=rain::screen.load();
    const bool labels=(shaderBits&3)==3 || (shaderBits&12)==12;
    if(controls::atTitle || c==rain::unknown || c==rain::startMenu)return labels;
    return right && (c==rain::sleeping || c==rain::inventory || c==rain::tutorial ||
           (c==rain::tooltip && right>1) || (right>1 && (shaderBits&5)));
}
inline bool canCapture() {
    if (!TryAcquireSRWLockShared(&gate)) return false;
    const bool available=channel && !channel->blocked && channel->state==Channel::idle &&
#ifdef EIDOLON_CONTROLS
        channel->openingFrames>=5 &&
#endif
        (!channel->transfers || GetTickCount()-channel->queued>=25 ||
         (extent::smallPanel() && channel->pointerChanged() &&
          (tracking::tick()-channel->offeredAt)*channel->ms>=8.0));
    if(available){drawGeneration=channel->generation.load();drawScreen=unsigned(rain::screen.load());}
    ReleaseSRWLockShared(&gate);
    return available;
}
inline void closeMenu() {
    AcquireSRWLockShared(&gate);
    if (channel) channel->visible(false);
    ReleaseSRWLockShared(&gate);
}
// Tags describe this captured Scaleform image, never the next input state.
// Only recognize stock field drawings with the normal status tail and
// optional tool-selector suffix. Keep all other movies intact.
inline float bowPhase=0;
inline void observeDraw(IDirect3DDevice9* d){
    bowPhase=0;
    if(drawScreen!=rain::fieldView || right<11 || triangles[0]<1946 || triangles[0]>2018)return;
    // Scaleform bow's first vector batch. c7.x (CPU vertex constant state)
    // grows with authored draw. Fit the moving corner between observed endpoints.
    float row[4]{};
    if(SUCCEEDED(d->GetVertexShaderConstantF(7,row,1)) && row[0]>3.90e-6f && row[0]<4.21e-6f)
        bowPhase=std::clamp((4.18915e-6f-row[0])/2.63e-7f,0.f,1.f);
}
inline Drawing drawing(){
    if(right<8 || right>20 || drawScreen!=rain::fieldView)return {};
    const auto* p=triangles;
    unsigned count=right-4;
    if(p[count]!=48 || !singleStatus(p+count+1))return {};
    // Quick compass reselect batches the fourth housing draw with the
    // selector, before the optional needle. This is not the usual suffix.
    if((count==8 || (count==10 && p[8]==346 && p[9]==28)) &&
       p[0]==1532 && p[1]==1318 && p[2]==576 && p[3]==1965 && p[4]==981 &&
       p[5]==390 && p[6]==1152 && p[7]==336)return {Foreground::compass,true};
    if(count==11 && p[0]==1532 && p[1]==1318 && p[2]==576 && p[3]==48 &&
       toolSelector(p+4) && p[9]==346 && p[10]==28)return {Foreground::compass,true};
    const bool icons=count>=9 && toolSelector(p+count-5);
    if(icons)count-=5;
    if((count==4 || (count==6 && p[4]==346 && p[5]==28)) &&
       p[0]==1532 && p[1]==1318 && p[2]==576 && p[3]==48)return {Foreground::compass,icons};
    if(count==8 && p[0]==2021 && p[1]==168 && p[2]>=7000 && p[2]<7140 &&
       p[4]==1879 && p[5]==1989 && p[6]==1908)return {Foreground::rod,icons};
    // The animated tail is retessellated even at the same draw phase.
    // Identify the bow body inside the verified field/status layout above.
    if(count>=7 && count<=9 && p[0]>=1946 && p[0]<=2018 && p[1]>=1914 && p[1]<=2004 &&
       p[2]>=1839 && p[2]<=1866)
        return {Foreground::bow,icons,bowPhase};
    return {};
}
inline void publish(IDirect3DDevice9* d) {
    if (!TryAcquireSRWLockShared(&gate)) return;
    if (channel) {
        const bool open=active && !failed && matchesMenu() && (!redirect || composited);
        const auto role=open?movieRole(rain::screen.load()):unsigned(rain::unknown);
        channel->visible(open,open && pointerMovie(role));
        if (active) {
            (open?(redirect?channel->captured:channel->open):channel->closed).add(drawTicks*channel->ms);
            if (failed || (redirect && !composited)) {
                ++channel->rejected;
                if(blits!=2)++rejectedBlit;
                else if(composited)++multi;
                else if(lastReason==2)++mismatch;
                else ++stateRejects;
            }
            if(right>highWater)highWater=right;
        }
        if (rain::itemTrial()) {
            static DWORD next=0; auto now=GetTickCount();
            if (now>=next) {
                next=now+450;
                if(auto f=rain::trace(L"draws.txt")){
                    fprintf(f,"%lu ctx=%u blits=%u R=%u L=%u mask=%u fail=%u composite=%u open=%u : ",now,unsigned(rain::screen.load()),blits,right,left,shaderBits,failed,composited,open);
                    for(unsigned j=0;j<right && j<_countof(triangles);++j)fprintf(f,"%u,",triangles[j]);
                    fprintf(f,"\n");fclose(f);
                }
            }
        }
        // Never relabel an old-role capture with the lifetime established at publish.
        if (open && redirect && drawGeneration==channel->generation.load() &&
            drawScreen==unsigned(rain::screen.load()) && !channel->blocked && channel->state==Channel::idle) {
            channel->role=role;
            channel->modal=channel->interactive;
            channel->bow=!channel->modal && (drawScreen==rain::fieldView || drawScreen==rain::tooltip) && rain::drawn.load(std::memory_order_relaxed);
            channel->binocular=!channel->modal && optics::renderPower>1;
            channel->drawingInfo=channel->modal || channel->binocular ? Drawing{} : drawing();
            channel->capturedAt=tracking::tick();
            channel->action=controls::pointerStamp.load();
            channel->offer(d);
        }
    }
    ReleaseSRWLockShared(&gate);
}
