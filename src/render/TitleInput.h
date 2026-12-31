// Included in controls on the game thread. Only changes during title input,
// without player actions, device identifiers or ongoing gameplay logging.
inline void recordTitleInput(bool connected){
    static unsigned last=~0u,records=0;
    if(records>=16)return;
    const auto& choice=splitpad::choice;
    const bool armed=choice.inputs[splitpad::Automatic::xbox].armed;
    const bool ready=inputReady.load();
    const unsigned menu=menuGeneration.load();
    const bool shown=(menu&1)&&shownGeneration.load()==menu;
    DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    const bool foreground=pid==GetCurrentProcessId();
    const unsigned bits=foreground|(ready<<1)|(shown<<2)|(connected<<3)|(armed<<4)|
                        (cursor.active<<5)|(cursor.rearm<<6)|(unsigned(choice.active)<<7);
    if(last==bits)return;
    last=bits;
    ++records;
    wchar_t file[MAX_PATH]{};
    auto n=GetEnvironmentVariableW(L"EIDOLONVR_SESSION",file,MAX_PATH);
    if(!n||n>MAX_PATH-20)return;
    wcscat(file,L"\\title-input.log");
    if(auto f=_wfopen(file,L"a")){
        fprintf(f,"tick=%lu pidForeground=%lu game=%d ready=%d shown=%d stock=%d xboxArmed=%d source=%u eligible=%d rearm=%d blocked=%u eligiblePolls=%u\n",
            GetTickCount(),pid,foreground,ready,shown,connected,armed,unsigned(choice.active),
            cursor.active,cursor.rearm,titleBlocked.load(),titleEligible.load());
        fclose(f);
    }
}
