// Magma names are ASCII CRC32. Only page controls and the two explicitly
// identified table rows move; shared button/slider artwork stays local.
enum class UiAnchor { Left, Center, Right, Stretch };
static bool ui_id_in(unsigned id, std::initializer_list<unsigned> ids) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}
static UiAnchor native_ui_anchor(unsigned page, unsigned control) {
    using A = UiAnchor;
    // Save-list time column, and keyboard/gamepad binding cells.
    if (page == 0x44f63a32 && control == 0xcfa6377b) return A::Right;
    if (page == 0xb0c372da && ui_id_in(control,
            {0x44790c20,0xb8f6b673,0xcf667fec,0x2aaf279b})) return A::Right;
    // Confirmation dialogs keep their content together at screen center.
    if (ui_id_in(page,{0x05e006e4,0x29dedbfe,0x4f5c50e1,0xad4a224f})) {
        if (page == 0x05e006e4 && control == 0x9e026a73) return A::Stretch;
        return A::Center;
    }
    // Main menu, options index and pause menu.
    if (ui_id_in(page,{0x9da62dfb,0x9ab9a8d7,0x4db4e170}))
        return ui_id_in(control,{0xaa7dca41,0x70a1ea5f,0x6738a66c,0xe8b0e2ed}) ? A::Right : A::Left;
    if (page == 0x9bf4afdd) // Profile selection
        return ui_id_in(control,{0xb8f6b673,0x81af6834,0xe39878ab}) ? A::Right : A::Left;
    if (ui_id_in(page,{0x19875f6f,0x75b52d01})) // Profile name / virtual keyboard
        return ui_id_in(control,{0xeaf7576f,0x887ae5cd,0xcdfc6e09}) ? A::Left : A::Right;
    if (ui_id_in(page,{0x52829828,0x2fe984a2})) { // Load / save
        if (control == 0x9e026a73) return A::Stretch;
        return control == 0x9216050a ? A::Right : A::Left;
    }
    // PC settings: move the complete right column, including values and arrows.
    if (ui_id_in(page,{0x934cf311,0x3e8403e5,0x551b6e53,0x290f5b36,0x90464494,0x53195f2a})) {
        if (ui_id_in(control,{
            0xaa7dca41,0x123b4c35, // logo, restore defaults
            0xa3460db2,0x1f81195d,0x0ecb62b2,0x093ee0f0,0x064f385f,0xd00187dc,
            0x3d95e0b5,0xdb88c135,0xa27a34da,0x3829a0e8,0x79997b89,0x0caa2cc0,0xb467b4a9,
            0x5d110e21,0xc4185f9b,0xb31f6f0d,0x2d7bfaae,0x8d5d76ef,0x3590ee86,0x14cfafe4,0xb34a6126,
            0x6bd238d7,0x187bf294,0x853d7c66,0xb08d2c7a,0x680cb67a,0x6d3a4945,0xd94c6fc0,0x0ad9c11d,
            0xc6c9783f,0x7e04e056,0x0cadb09a,0xb46028f3,0x5ee77108,0xe62ae961,0x586dfb77,0xe0a0631e,
            0x677cc779,0xfe7596c3,0x8972a655,0xdda10e42,0x44a85ff8,0x4c6ca5ff,0xd565f445,0xa262c4d3,
            0xdfc0906b,0x46c9c1d1,0x31cef147,0xb77a47ea,0x4315d41d,0xb3bda963,0x0b70310a,
            0xcab1762e,0x53b82794,0x24bf1702,0xbadb82a1,
            0x6e7b7dc0,0x13f21092,0xc675f8fb,0xdf036333,0x3a415a89,0x0d73219f
        })) return A::Right;
        return A::Left;
    }
    // Extra-feature pages retain their left navigation and right credits.
    if (ui_id_in(page,{0x7efacd13,0x6e7a10b6,0xf4899b1e,0x9d9cabda,0x60594e54})) {
        if (ui_id_in(control,{0x6738a66c,0xe8b0e2ed})) return A::Right;
        if (page == 0x60594e54 && !ui_id_in(control,{0xeaf7576f,0xcdfc6e09})) return A::Center;
    }
    // Combo help: two columns, centered subtitle, edge navigation.
    if (ui_id_in(page,{0x4be72711,0xd2ee76ab,0xa5e9463d,0x3b8dd39e,0x4c8ae308,0xd583b2b2,0xa2848224,
                      0x392e1b80,0xbfba692e,0x74e6ba8b,0x69e38a33,0xa2bf5996,0x242b2b38})) {
        if (ui_id_in(control,{0xa41dbf02,0x49a7b621,0x4998a2fb,0xeb78cff1,0x83ffd2c2})) return A::Right;
        if (control == 0x6932dae3) return A::Center;
    }
    return A::Left;
}
static int native_ui_width(unsigned width, unsigned height) {
    return height ? std::max(640, (int)std::lround(480.0 * width / height)) : 640;
}
static int native_ui_offset(UiAnchor anchor, int width) {
    return anchor == UiAnchor::Right ? width-640 : anchor == UiAnchor::Center ? (width-640)/2 : 0;
}
// The native HUD origin is (1/64 width, ~1/48 height): equal pixel margins
// in its 4:3 reference layout. Keep that equal inset and the square artwork
// at every aspect. The engine applies the offset BEFORE dividing X by this
// aspect factor (0x462AD0 -> 0x44CE20), so it is not a screen-pixel offset.
static double native_hud_aspect(unsigned width, unsigned height) {
    return width && height ? .75 * width / height : 1.0;
}
static int native_hud_offset(unsigned width, unsigned height) {
    if (!width || !height) return 0;
    return (int)std::lround((height*4.0/3-width)*.5*native_hud_aspect(width,height));
}
