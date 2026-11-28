// Screen-relative settings shared by D3D9 and the Bink compositor.
static TextBounds g_uiTextBounds;

struct SubtitleLayout {
    float zh, en, lineZh, lineEn, separation, top, height;
};

static SubtitleLayout subtitle_layout(const Cue& cue, int width, int height,
                                      const SubtitleStyle& style, const TextBounds& occupied = {}) {
    float zh = height * style.height, en = zh * (2.f / 3.f);
    const auto label = speaker_label(cue);
    float widest = 0;
    for (size_t i = 0; i < cue.zh.size(); ++i)
        widest = fmaxf(widest, text_width((i == 0 ? label : L"") + cue.zh[i], zh));
    for (const auto& line : cue.en) widest = fmaxf(widest, text_width(line, en));
    float fit = widest > width * .9f ? width * .9f / widest : 1.f;
    zh *= fit; en *= fit;
    float separation = cue.en.empty() ? 0 : zh * .25f;
    float total = cue.zh.size() * zh * g_cfg.gap + cue.en.size() * en * g_cfg.gap + separation;
    // Native UI text is measured in normalized screen coordinates this frame.
    // Avoid the entire visible text block, including multi-line tutorials.
    auto placement = place_caption(total,height,style.bottom,occupied);
    zh *= placement.scale; en *= placement.scale; separation *= placement.scale; total *= placement.scale;
    return {zh, en, zh * g_cfg.gap, en * g_cfg.gap, separation, placement.top, total};
}
