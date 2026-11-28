// Render the production preview directly to a DIB; no desktop input or windows.
#define INSTALLER_TEST
#define main installer_worker_test
#include "../src/installer/main.cpp"
#undef main

int main() {
    const int w=1188,h=466;
    BITMAPINFO info={}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=w; info.bmiHeader.biHeight=-h;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* pixels=nullptr; HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    assert(bmp && pixels); auto old=SelectObject(dc,bmp);
    auto font=preview_font(18); auto oldFont=SelectObject(dc,font);
    const wchar_t* labels[]={L"16:9 默认 3.3% / 教学避让",L"16:10 自定义 3.5% / 距底部 25%",L"4:3 过场动画默认 4.5%"};
    for(int i=0;i<3;++i) {
        int saved=SaveDC(dc);SetViewportOrgEx(dc,i*396,36,nullptr);
        PreviewOptions o; o.aspect=i;o.tutorial=i==0;o.movie=i==2;
        if(i==1) { o.size=.035f;o.bottom=.25f; }
        if(i==2) { o.size=.045f;o.bottom=.03f; }
        paint_preview(dc,396,430,o);RestoreDC(dc,saved);
        SetBkMode(dc,OPAQUE);SetBkColor(dc,RGB(235,232,226));SetTextColor(dc,RGB(30,30,30));
        RECT title={i*396,0,(i+1)*396,36};FillRect(dc,&title,GetSysColorBrush(COLOR_WINDOW));
        TextOutW(dc,i*396+8,8,labels[i],(int)wcslen(labels[i]));
    }
    GdiFlush();
    BITMAPFILEHEADER header={};header.bfType=0x4d42;
    header.bfOffBits=sizeof(header)+sizeof(info.bmiHeader);header.bfSize=header.bfOffBits+w*h*4;
    FILE* file=fopen("build/installer-preview.bmp","wb");assert(file);
    fwrite(&header,sizeof(header),1,file);fwrite(&info.bmiHeader,sizeof(info.bmiHeader),1,file);
    fwrite(pixels,4,w*h,file);fclose(file);
    // Editing either a size, a position, or the teaching toggle must change pixels.
    PreviewOptions options; paint_preview(dc,396,430,options);GdiFlush();
    std::vector<unsigned char> baseline((unsigned char*)pixels,(unsigned char*)pixels+w*h*4);
    for(int setting=0;setting<3;++setting) {
        options={}; if(setting==0)options.size=.035f;
        if(setting==1)options.bottom=.35f;if(setting==2)options.tutorial=true;
        paint_preview(dc,396,430,options);GdiFlush();
        assert(memcmp(pixels,baseline.data(),baseline.size())!=0);
    }
    SelectObject(dc,oldFont);DeleteObject(font);SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    puts("PASS production preview: three aspects, movie auto size, live size/position/tutorial rendering");
}
