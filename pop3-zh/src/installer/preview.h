// Native GDI preview. The full frame uses the same placement math as the DLL;
// a separate detail view makes small subtitles legible at thumbnail size.
static HWND previewWindow, previewAspect, previewType, previewTutorial;
struct PreviewOptions {
    int aspect = 0;
    bool movie = false, tutorial = false;
    float size = .033f, bottom = .03f;
};
static int CALLBACK check_font_proc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) {
    *(bool*)lp = true;
    return 0;
}
static const wchar_t* preview_font_family() {
    static const wchar_t* cached = nullptr;
    if (cached) return cached;
    HDC dc = GetDC(nullptr);
    LOGFONTW lf = {}; lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, L"Noto Serif SC");
    bool hasNoto = false;
    EnumFontFamiliesExW(dc, &lf, check_font_proc, (LPARAM)&hasNoto, 0);
    ReleaseDC(nullptr, dc);
    cached = hasNoto ? L"Noto Serif SC" : L"SimSun";
    return cached;
}
static HFONT preview_font(float px, int weight = FW_NORMAL) {
    return CreateFontW(-(int)fmaxf(1,roundf(px)),0,0,0,weight,0,0,0,
                       DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,preview_font_family());
}
static HFONT preview_ui_font(float px, int weight = FW_NORMAL) {
    return CreateFontW(-(int)fmaxf(1,roundf(px)),0,0,0,weight,0,0,0,
                       DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
}
static int preview_text_width(HDC dc, const wchar_t* text, float px) {
    auto font=preview_font(px); auto old=SelectObject(dc,font); SIZE size={};
    GetTextExtentPoint32W(dc,text,(int)wcslen(text),&size);
    SelectObject(dc,old); DeleteObject(font); return size.cx;
}
static void preview_line(HDC dc,const wchar_t* text,float center,float top,float px,
                         COLORREF color,bool speaker=false) {
    auto font=preview_font(px); auto old=SelectObject(dc,font); SIZE extent={};
    int count=(int)wcslen(text); GetTextExtentPoint32W(dc,text,count,&extent);
    int left=(int)(center-extent.cx*.5f), y=(int)roundf(top);
    int shadow=(int)fmaxf(1,roundf(caption_shadow(px)));
    SetTextColor(dc,RGB(12,10,8)); TextOutW(dc,left+shadow,y+shadow,text,count);
    SetTextColor(dc,color); TextOutW(dc,left,y,text,count);
    if(speaker) { SetTextColor(dc,RGB(232,184,90)); TextOutW(dc,left,y,text,3); }
    SelectObject(dc,old); DeleteObject(font);
}
static void frame_box(HDC dc, const RECT& r, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FrameRect(dc, &r, brush);
    DeleteObject(brush);
}
static HBITMAP preview_bg_bitmap(int& outW, int& outH) {
    static HBITMAP cached = nullptr;
    static int bw = 0, bh = 0;
    if (!cached) {
        cached = (HBITMAP)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
        if (!cached) cached = (HBITMAP)LoadImageW(nullptr, L"src/installer/preview_bg.bmp", IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
        if (cached) {
            BITMAP bm = {};
            GetObjectW(cached, sizeof(bm), &bm);
            bw = bm.bmWidth; bh = bm.bmHeight;
        }
    }
    outW = bw; outH = bh;
    return cached;
}
static void draw_cropped_bg(HDC dc, int dstX, int dstY, int dstW, int dstH, float targetRatio, float focusY0 = 0.f, float focusY1 = 1.f) {
    int srcW = 0, srcH = 0;
    HBITMAP bmp = preview_bg_bitmap(srcW, srcH);
    if (!bmp || srcW <= 0 || srcH <= 0) {
        RECT r = {dstX, dstY, dstX + dstW, dstY + dstH};
        HBRUSH b = CreateSolidBrush(RGB(34, 32, 30));
        FillRect(dc, &r, b); DeleteObject(b);
        return;
    }
    int sy0 = (int)(srcH * focusY0), sy1 = (int)(srcH * focusY1);
    int cropH = fmaxf(1, sy1 - sy0);
    int cropW = srcW;
    if (focusY0 == 0.f && focusY1 == 1.f) {
        float srcRatio = (float)srcW / (float)srcH;
        if (targetRatio < srcRatio) cropW = (int)roundf(srcH * targetRatio);
        else if (targetRatio > srcRatio) cropH = (int)roundf(srcW / targetRatio);
        sy0 = (srcH - cropH) / 2;
    }
    int sx0 = (srcW - cropW) / 2;
    HDC mem = CreateCompatibleDC(dc);
    auto old = SelectObject(mem, bmp);
    int oldMode = SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchBlt(dc, dstX, dstY, dstW, dstH, mem, sx0, sy0, cropW, cropH, SRCCOPY);
    SetStretchBltMode(dc, oldMode);
    SelectObject(mem, old);
    DeleteDC(mem);
}
static void paint_preview(HDC dc, int width, int height, const PreviewOptions& options) {
    RECT bounds={0,0,width,height};
    HBRUSH outer=CreateSolidBrush(RGB(246,243,237));
    FillRect(dc,&bounds,outer); DeleteObject(outer);
    frame_box(dc, bounds, RGB(214,205,190));
    SetBkMode(dc,TRANSPARENT);

    float ratio=options.aspect==1?1.6f:options.aspect==2?4.f/3.f:16.f/9.f;
    int frameArea=height*72/100;
    int maxW=width-24, maxH=frameArea-20;
    int w=maxW, h=(int)(w/ratio);
    if(h>maxH) { h=maxH; w=(int)(h*ratio); }
    int x=(width-w)/2, y=(frameArea-h)/2 + 2;

    // Outer matting & warm gold bezel around viewport
    RECT bezel={x-2,y-2,x+w+2,y+h+2};
    frame_box(dc, bezel, RGB(175,148,102));
    RECT innerBezel={x-1,y-1,x+w+1,y+h+1};
    frame_box(dc, innerBezel, RGB(45,38,30));

    // Real in-game scene background cropped proportionally to the chosen aspect ratio
    draw_cropped_bg(dc, x, y, w, h, ratio);

    if(options.movie) {
        // Movie letterbox accent lines
        int barH = (int)fmaxf(5.f, (float)(h/18));
        RECT topBar={x, y, x+w, y+barH};
        RECT botBar={x, y+h-barH, x+w, y+h};
        HBRUSH cineBrush=CreateSolidBrush(RGB(14,13,12));
        FillRect(dc,&topBar,cineBrush); FillRect(dc,&botBar,cineBrush);
        DeleteObject(cineBrush);
    }

    // Small badge in top-right of viewport showing aspect & mode
    const wchar_t* badgeText = options.movie ?
        (options.aspect==1 ? L"16:10 · 过场动画" : options.aspect==2 ? L"4:3 · 过场动画" : L"16:9 · 过场动画") :
        (options.aspect==1 ? L"16:10 · 游玩对白" : options.aspect==2 ? L"4:3 · 游玩对白" : L"16:9 · 游玩对白");
    auto badgeFont = preview_ui_font(fmaxf(11.f, 11.f*width/396.f));
    auto oldBadgeFont = SelectObject(dc, badgeFont);
    SIZE badgeSz={}; GetTextExtentPoint32W(dc, badgeText, (int)wcslen(badgeText), &badgeSz);
    RECT badgeRect={x+w-badgeSz.cx-14, y+6, x+w-4, y+badgeSz.cy+12};
    HBRUSH badgeBg=CreateSolidBrush(RGB(24,24,28));
    FillRect(dc,&badgeRect,badgeBg); DeleteObject(badgeBg);
    frame_box(dc, badgeRect, RGB(110,96,72));
    SetTextColor(dc, RGB(220,206,178));
    TextOutW(dc, badgeRect.left+5, badgeRect.top+3, badgeText, (int)wcslen(badgeText));
    SelectObject(dc, oldBadgeFont); DeleteObject(badgeFont);

    TextBounds tutorial;
    if(!options.movie && options.tutorial) tutorial.include(.15f,.79f,.85f,.94f);
    float size=options.size;
    float zh=h*size,en=zh*2/3;
    const wchar_t* chinese=L"王子：到处都是战斗的痕迹，巴比伦的守卫呢？";
    const wchar_t* english=L"Everywhere there are signs of battle, what of Babylon's guard?";
    float widest=fmaxf((float)preview_text_width(dc,chinese,zh),
                      (float)preview_text_width(dc,english,en));
    float fit=widest>w*.9f?w*.9f/widest:1;
    zh*=fit;en*=fit;
    auto place=place_caption(zh*1.22f+en*1.22f+zh*.25f,(float)h,options.bottom,tutorial);
    zh*=place.scale;en*=place.scale;
    int saved=SaveDC(dc); IntersectClipRect(dc,x,y,x+w,y+h);
    preview_line(dc,chinese,x+w*.5f,y+place.top,zh,RGB(245,235,215),true);
    preview_line(dc,english,x+w*.5f,y+place.top+zh*1.47f,en,RGB(216,208,192));
    if(tutorial.visible()) {
        // Native tutorial prompts appear directly on the game scene without a box
        preview_line(dc,L"按住 [右键] 跑向墙壁，",x+w*.5f,y+h*.795f,h*.042f,RGB(242,238,230));
        preview_line(dc,L"即可向上蹬墙",x+w*.5f,y+h*.855f,h*.042f,RGB(242,238,230));
    }
    RestoreDC(dc,saved);

    // Magnified subtitle detail card (using bottom crop of the real scene as backdrop)
    auto labelFont=preview_ui_font(12.5f*width/396.f, FW_SEMIBOLD);
    auto oldFont=SelectObject(dc,labelFont);
    SetTextColor(dc,RGB(92,82,68));
    const wchar_t* label=L"字幕细节放大预览（无黑底 · 金色说话人 · 中英双语）";
    TextOutW(dc,10,frameArea+2,label,(int)wcslen(label));
    SelectObject(dc,oldFont);DeleteObject(labelFont);

    const wchar_t* detailZh = L"王子：到处都是战斗的痕迹。";
    const wchar_t* detailEn = L"Everywhere there are signs of battle.";
    float detail=fmaxf(14.f*width/396.f,fminf(zh*2.4f,22.f*width/396.f));
    float detailWidth=(float)preview_text_width(dc,detailZh,detail);
    if(detailWidth>width*.90f) detail*=width*.90f/detailWidth;
    RECT detailBox={10,frameArea+24,width-10,height-10};
    draw_cropped_bg(dc, detailBox.left, detailBox.top, detailBox.right-detailBox.left, detailBox.bottom-detailBox.top, 4.f, 0.72f, 0.96f);
    frame_box(dc, detailBox, RGB(175,148,102));

    int boxH = detailBox.bottom - detailBox.top;
    int blockH = (int)roundf(detail * 2.35f);
    float startY = detailBox.top + fmaxf(8.f, (boxH - blockH) * 0.5f);

    saved=SaveDC(dc);IntersectClipRect(dc,detailBox.left+2,detailBox.top+2,detailBox.right-2,detailBox.bottom-2);
    preview_line(dc,detailZh,width*.5f,startY,detail,RGB(245,235,215),true);
    preview_line(dc,detailEn,width*.5f,startY+detail*1.45f,detail*2/3,RGB(216,208,192));
    RestoreDC(dc,saved);
}
static LRESULT CALLBACK preview_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_ERASEBKGND) return 1;
    if(msg!=WM_PAINT) return DefWindowProcW(hwnd,msg,wp,lp);
    PAINTSTRUCT paint; HDC out=BeginPaint(hwnd,&paint);
    RECT bounds; GetClientRect(hwnd,&bounds);
    HDC dc=CreateCompatibleDC(out); HBITMAP bitmap=CreateCompatibleBitmap(out,bounds.right,bounds.bottom);
    auto oldBitmap=SelectObject(dc,bitmap);
    PreviewOptions options;
    options.aspect=(int)SendMessageW(previewAspect,CB_GETCURSEL,0,0);
    options.movie=SendMessageW(previewType,CB_GETCURSEL,0,0)==1;
    options.tutorial=SendMessageW(previewTutorial,BM_GETCHECK,0,0)==BST_CHECKED;
    int first=options.movie?2:0;
    float defaultSize = options.movie ? .045f : .033f;
    options.size=(float)wcstod(text_of(subtitleBoxes[first]).c_str(),nullptr)/100;
    options.bottom=(float)wcstod(text_of(subtitleBoxes[first+1]).c_str(),nullptr)/100;
    if(!std::isfinite(options.size)) options.size=defaultSize;
    if(!std::isfinite(options.bottom)) options.bottom=.03f;
    options.size=fminf(.08f,fmaxf(.005f,options.size));
    options.bottom=fminf(.9f,fmaxf(0,options.bottom));
    paint_preview(dc,bounds.right,bounds.bottom,options);
    BitBlt(out,0,0,bounds.right,bounds.bottom,dc,0,0,SRCCOPY);
    SelectObject(dc,oldBitmap); DeleteObject(bitmap); DeleteDC(dc); EndPaint(hwnd,&paint); return 0;
}
static void refresh_preview() { if(previewWindow) InvalidateRect(previewWindow,nullptr,FALSE); }
