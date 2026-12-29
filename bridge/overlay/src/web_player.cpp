// A user-selected RadioWeb song may be loaded before Chrome publishes a
// media session. This single, narrow action runs on the media worker only.
// No focus changes, global media buttons, URL reads, navigation or song picks.
#include "web_launch.hpp"
#include <oleauto.h>
#include <UIAutomation.h>
#include <wrl/client.h>
namespace fm::radio_web {
namespace {
using Microsoft::WRL::ComPtr;
using Element=ComPtr<IUIAutomationElement>;
using Condition=ComPtr<IUIAutomationCondition>;
bool matchWindow(HWND w,DWORD expected) noexcept {
    DWORD pid=0;
    wchar_t cls[80]{},title[1024]{};
    return GetWindowThreadProcessId(w,&pid) && pid==expected &&
        !GetWindow(w,GW_OWNER) && IsWindowVisible(w) &&
        GetClassNameW(w,cls,80)>0 && !wcscmp(cls,L"Chrome_WidgetWin_1") &&
        GetWindowTextW(w,title,1024)>0 && vice_transport::playerWindow(title);
}
struct Matches { DWORD pid; HWND handle{}; int count=0; };
BOOL CALLBACK collect(HWND w,LPARAM param){
    auto& m=*reinterpret_cast<Matches*>(param);
    if(matchWindow(w,m.pid)){m.handle=w;++m.count;}
    return m.count<=1;
}
Condition by(IUIAutomation* ui,PROPERTYID prop,const wchar_t* value){
    Condition result;
    VARIANT v{};v.vt=VT_BSTR;v.bstrVal=SysAllocString(value);
    if(v.bstrVal)ui->CreatePropertyCondition(prop,v,&result);
    VariantClear(&v);return result;
}
Condition role(IUIAutomation* ui,int value){
    Condition result;
    VARIANT v{};v.vt=VT_I4;v.lVal=value;
    ui->CreatePropertyCondition(UIA_ControlTypePropertyId,v,&result);return result;
}
Element one(const Element& root,const Condition& condition,bool& multiple){
    if(!root || !condition)return {};
    ComPtr<IUIAutomationElementArray> items;
    int n=0;
    if(FAILED(root->FindAll(TreeScope_Descendants,condition.Get(),&items)) || !items ||
       FAILED(items->get_Length(&n)))return {};
    if(n>1)multiple=true;
    Element child;
    if(n==1)items->GetElement(0,&child);
    return child;
}
bool label(const Element& e,bool (*test)(std::wstring_view)){
    if(!e)return false;
    BSTR s=nullptr;
    const bool ok=SUCCEEDED(e->get_CurrentName(&s)) && s && test(std::wstring_view(s,SysStringLen(s)));
    SysFreeString(s);return ok;
}
bool hasSong(IUIAutomation* ui,const Element& bar){
    const auto c=role(ui,UIA_TextControlTypeId);
    ComPtr<IUIAutomationElementArray> a;
    int n=0;
    if(!bar || !c || FAILED(bar->FindAll(TreeScope_Descendants,c.Get(),&a)) || !a ||
       FAILED(a->get_Length(&n)) || n>100)return false;
    for(int i=0;i<n;++i){
        Element item;
        if(SUCCEEDED(a->GetElement(i,&item)) && label(item,vice_transport::durationLabel))return true;
    }
    return false;
}
}
Click startLoadedPlayer(Binding b,const std::function<bool()>& stillAllowed) noexcept {
    try{
        if(!valid(b) || !stillAllowed())return Click::changed;
        Matches m{b.pid};
        EnumWindows(collect,reinterpret_cast<LPARAM>(&m));
        if(m.count!=1)return m.count ? Click::ambiguous : Click::unavailable;
        ComPtr<IUIAutomation> u;
        if(FAILED(CoCreateInstance(__uuidof(CUIAutomation8),nullptr,CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&u))) || !u)return Click::unavailable;
        ComPtr<IUIAutomation2> bounded;
        if(SUCCEEDED(u.As(&bounded))){
            bounded->put_ConnectionTimeout(1200);
            bounded->put_TransactionTimeout(1800);
        }
        Element root;
        if(FAILED(u->ElementFromHandle(m.handle,&root)) || !root)return Click::unavailable;
        auto roleBar=role(u.Get(),UIA_ToolBarControlTypeId);
        auto player=by(u.Get(),UIA_NamePropertyId,L"Player bar");
        Condition both;
        if(!roleBar || !player || FAILED(u->CreateAndCondition(roleBar.Get(),player.Get(),&both)))
            return Click::unavailable;
        bool multiple=false;
        const auto bar=one(root,both,multiple);
        auto group=one(bar,by(u.Get(),UIA_AutomationIdPropertyId,L"play-pause-button"),multiple);
        auto button=one(group,role(u.Get(),UIA_ButtonControlTypeId),multiple);
        if(multiple)return Click::ambiguous;
        if(!label(group,vice_transport::playLabel) || !label(button,vice_transport::playLabel) ||
           !hasSong(u.Get(),bar))return Click::unavailable;
        ComPtr<IUIAutomationInvokePattern> action;
        BOOL enabled=FALSE;
        if(FAILED(button->GetCurrentPatternAs(UIA_InvokePatternId,IID_PPV_ARGS(&action))) || !action ||
           FAILED(button->get_CurrentIsEnabled(&enabled)) || !enabled)return Click::unavailable;
        Matches check{b.pid};
        EnumWindows(collect,reinterpret_cast<LPARAM>(&check));
        if(check.count!=1 || check.handle!=m.handle || !same_binding(b,from_shortcut()) ||
           !stillAllowed() || !label(group,vice_transport::playLabel) ||
           !label(button,vice_transport::playLabel) || !matchWindow(m.handle,b.pid))
            return Click::changed;
        return SUCCEEDED(action->Invoke())?Click::sent:Click::unavailable;
    }catch(...){return Click::unavailable;}
}
} // namespace fm::radio_web
