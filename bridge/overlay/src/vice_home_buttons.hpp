#pragma once
// Native navigation within the empty home grid row. These are new Vice Air
// controls with their own event names. No stock app id or command is reused.
// PhoneKit's public UI component vocabulary is credited in NOTES-535.md.
#include "../third_party/vicehook-ui/rbf.hpp"
namespace vicehome::buttons {
using namespace va_rbf;
inline constexpr char baseNav[]="NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV";
inline constexpr char gridNav[]="NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV NAV_FLAGS_RAYCAST";
// Use spatial navigation only for the game's grid. A horizontal stack
// gives the phone an ordered set of three stops. A raycast between siblings
// of a generic panel could only reach the first button on the test handset.
inline constexpr char ownNav[]="NAV_FLAGS_WRAPPING_X NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV";
inline constexpr char stackName[]="STACK_ViceAirPlayback";
inline constexpr int keyWidth=84,keyGap=6,groupWidth=3*keyWidth+2*keyGap;
inline constexpr char imageName[]="IMG_ViceAirTransport";
inline constexpr char prev[]="VICE_AIR_HOME_PREV";
inline constexpr char toggle[]="VICE_AIR_HOME_TOGGLE";
inline constexpr char next[]="VICE_AIR_HOME_NEXT";
inline void box(Tokens& out,int w,int h,const char* horizontal,const char* vertical="VALIGN_CENTER"){
    put(out,{open("LayoutParams"),number(kFloat,"width",w),number(kFloat,"height",h)});
    word(out,"widthContentMode","CONTENT_MODE_RAW");word(out,"heightContentMode","CONTENT_MODE_RAW");
    word(out,"horizontalAlignment",horizontal);word(out,"verticalAlignment",vertical);
    out.push_back(close());
}
inline void nav(Tokens& out,const char* flags){
    put(out,{open("BehaviorSet"),open("Behaviors"),open("Item",1),type("uiScreenNavigationBehavior")});
    word(out,"Name","navigable");
    out.push_back(open("NavData"));word(out,"Flags",flags);
    put(out,{close(),close(),close(),close()});
}
inline void focusMark(Tokens& out,const char* name,int w,int h,int opacity,const char* vertical){
    put(out,{open("Item",1),type("UIRectangle")});
    box(out,w,h,"HALIGN_CENTER",vertical);
    put(out,{open("BindingSet"),open("LinkRequests"),open("Item"),open("MemberPath")});
    word(out,"PathType","PATH_LOCAL");word(out,"Path","Visible");
    put(out,{close(),open("BindingSetup")});
    word(out,"PathType","PATH_LOCAL");
    word(out,"Path","^.^.BehaviorSet.Behaviors.focusable.Focused");
    put(out,{close(),close(),close(),close()});
    word(out,"Name",name);word(out,"Color","COLOR_THEME_ACCENT_PRIMARY");
    const int radius=h>16?14:3;
    put(out,{number(kInt,"Alpha",opacity),open("RadiusProperties"),number(kFloat,"RadiusX",radius),
        number(kFloat,"RadiusY",radius),close(),close()});
}
inline void button(Tokens& out,const char* name,const char* event){
    constexpr int w=keyWidth;
    put(out,{open("Item",1),type("rage__fwuiPanel")});box(out,w,63,"HALIGN_STRETCH");
    put(out,{open("BehaviorSet"),open("Behaviors"),open("Item",1),type("uiScreenFocusableBehavior")});
    word(out,"Name","focusable");
    put(out,{close(),open("Item",1),type("uiScreenSelectableBehavior")});
    word(out,"Name","selectable");word(out,"Flags","OP_TRIGGER_FLAGS_ON_SELECT");
    out.push_back(open("ScriptEventOp"));
    word(out,"EventChannel","CELLPHONE");word(out,"HashParameter",event);
    out.push_back(close());
    word(out,"HintText","IB_SELECT");word(out,"Message","rage__fwuiInputMessageAccept");
    put(out,{close(),close(),close()});
    word(out,"Name",name);out.push_back(open("Children"));
    focusMark(out,"RECT_VA_Tint",w-6,59,38,"VALIGN_CENTER");
    focusMark(out,"RECT_VA_Line",w-32,6,100,"VALIGN_BOTTOM");
    put(out,{close(),close()});
}
inline void contents(Tokens& out,const char* art){
    put(out,{open("Children"),open("Item",1),type("UIImage")});box(out,744,69,"HALIGN_CENTER");
    put(out,{open("SpecializedLayoutParams",1),type("rage__fwuiStretchParams")});
    word(out,"Stretch","FILL");out.push_back(close());
    word(out,"Name",imageName);word(out,"TiledTextureId",art);out.push_back(close());
    // Keep the background out of the focus order. These are the only
    // children in the navigable stack. The outer container remains in row 3.
    put(out,{open("Item",1),type("rage__fwuiStackPanel")});
    box(out,groupWidth,63,"HALIGN_RIGHT");
    nav(out,ownNav);
    put(out,{open("SpecializedLayoutParams",1),type("rage__StackPanelParams"),
        number(kFloat,"padding",keyGap)});
    word(out,"orientation","PANEL_ORIENT_HORIZONTAL");out.push_back(close());
    word(out,"Name",stackName);out.push_back(open("Children"));
    button(out,"BTN_VA_Previous",prev);
    button(out,"BTN_VA_PlayPause",toggle);
    button(out,"BTN_VA_Next",next);
    put(out,{close(),close(),close()});
}
}
