#pragma once
#include <cmath>

struct SubtitleStyle {
    float height = .033f;
    float bottom = .03f;
};
struct TextBounds {
    float left = 1, top = 1, right = 0, bottom = 0;
    bool visible() const { return left < right && top < bottom; }
    void include(float x0, float y0, float x1, float y1) {
        left = fminf(left,x0); top = fminf(top,y0);
        right = fmaxf(right,x1); bottom = fmaxf(bottom,y1);
    }
};
struct CaptionPlacement { float top, scale; };
static CaptionPlacement place_caption(float total, float height, float bottom, const TextBounds& occupied) {
    float end = height * (1-bottom), margin = height * .015f;
    if (occupied.visible()) end = fminf(end, occupied.top*height-margin);
    end = fmaxf(end,margin*2);
    float scale = total > end-margin ? (end-margin)/total : 1.f;
    return {end-total*scale,scale};
}
// Diagonal displacement <= 3 screen pixels; smaller letters get a closer shadow.
static float caption_shadow(float px) { return fminf(3.f/std::sqrt(2.f),fmaxf(.5f,px/12.f)); }
