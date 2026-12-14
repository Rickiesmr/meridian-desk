// T-R043-1: system shortcuts follow the pointer, and Win/Mac switcher keys are translated
// (upstream/moonlight-qt/app/streaming/input/syskeys.h). Built and run by tools/dev/syskeys_test.py.
#include "syskeys.h"

#include <gtest/gtest.h>

using namespace syskeys;

namespace {

std::vector<WireKey> feed(SwitcherRemap &r, short code, bool down, char mods, bool *handled = nullptr)
{
    std::vector<WireKey> out;
    const bool h = r.filter(code, down, mods, out);
    if (handled) {
        *handled = h;
    }
    return out;
}

bool same(const WireKey &k, short code, bool down, char mods)
{
    return k.code == code && k.down == down && k.modifiers == mods;
}

}  // namespace

TEST(WantGrab, PointerOnPictureWithFocusGrabs)
{
    EXPECT_TRUE(wantGrab(true, {true, true, false}));
}

TEST(WantGrab, ToolbarOutsideOrUnfocusedLeavesKeysLocal)
{
    EXPECT_FALSE(wantGrab(true, {true, true, true}));    // on the toolbar
    EXPECT_FALSE(wantGrab(true, {true, false, false}));  // moved out of the stream window
    EXPECT_FALSE(wantGrab(true, {false, true, false}));  // another app of this computer is in front
    EXPECT_FALSE(wantGrab(false, {true, true, false}));  // not streaming input
}

TEST(SwitcherRemap, SameSystemPassesThrough)
{
    SwitcherRemap r(SwitcherRemap::Off);
    bool handled = true;
    feed(r, kLAlt, true, kAlt, &handled);
    EXPECT_FALSE(handled);
    feed(r, kTab, true, kAlt, &handled);
    EXPECT_FALSE(handled);
}

TEST(SwitcherRemap, PcAltTabBecomesCommandTabOnMac)
{
    SwitcherRemap r(SwitcherRemap::PcToMac);
    bool handled = true;
    feed(r, kLAlt, true, kAlt, &handled);
    EXPECT_FALSE(handled);  // Alt alone is still Option until Tab comes

    auto out = feed(r, kTab, true, kAlt, &handled);
    ASSERT_TRUE(handled);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_TRUE(same(out[0], kLAlt, false, 0));
    EXPECT_TRUE(same(out[1], kLWin, true, kMeta | kExtended));
    EXPECT_TRUE(same(out[2], kTab, true, kMeta));

    out = feed(r, kTab, false, kAlt);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_TRUE(same(out[0], kTab, false, kMeta));

    // Tap again, then Shift+Tab to go back: still Command held, Alt never reappears
    out = feed(r, kTab, true, kAlt);
    EXPECT_TRUE(same(out[0], kTab, true, kMeta));
    feed(r, kTab, false, kAlt);
    out = feed(r, 0xA0, true, kAlt | kShift);
    EXPECT_TRUE(same(out[0], 0xA0, true, kMeta | kShift));
    out = feed(r, kTab, true, kAlt | kShift);
    EXPECT_TRUE(same(out[0], kTab, true, kMeta | kShift));

    // Letting go of Alt lets go of Command, and the switcher is over
    out = feed(r, kLAlt, false, kShift);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_TRUE(same(out[0], kLWin, false, kShift | kExtended));
    EXPECT_FALSE(r.active());
    feed(r, kTab, true, 0, &handled);
    EXPECT_FALSE(handled);
}

TEST(SwitcherRemap, RightAltIsReleasedAsItself)
{
    SwitcherRemap r(SwitcherRemap::PcToMac);
    feed(r, kRAlt, true, kAlt | kExtended);
    auto out = feed(r, kTab, true, kAlt);
    EXPECT_TRUE(same(out[0], kRAlt, false, kExtended));
}

TEST(SwitcherRemap, PcWinTabBecomesMissionControl)
{
    SwitcherRemap r(SwitcherRemap::PcToMac);
    bool handled = false;
    // The PC's Win key has already gone out as Control (swap-ctrl-cmd)
    auto out = feed(r, kTab, true, kCtrl, &handled);
    ASSERT_TRUE(handled);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_TRUE(same(out[0], kUp, true, kCtrl | kExtended));
    out = feed(r, kTab, false, kCtrl, &handled);
    ASSERT_TRUE(handled);
    EXPECT_TRUE(same(out[0], kUp, false, kCtrl | kExtended));
    feed(r, kTab, false, 0, &handled);  // a later plain Tab up is untouched
    EXPECT_FALSE(handled);
}

TEST(SwitcherRemap, PcCtrlTabIsLeftAlone)
{
    SwitcherRemap r(SwitcherRemap::PcToMac);
    bool handled = true;
    feed(r, kTab, true, kMeta, &handled);  // the PC's Ctrl is Command by now
    EXPECT_FALSE(handled);
}

TEST(SwitcherRemap, MacCommandTabBecomesAltTabOnPc)
{
    SwitcherRemap r(SwitcherRemap::MacToPc);
    feed(r, kLCtrl, true, kCtrl);  // Command, already swapped to Ctrl
    auto out = feed(r, kTab, true, kCtrl);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_TRUE(same(out[0], kLCtrl, false, 0));
    EXPECT_TRUE(same(out[1], kLAlt, true, kAlt));
    EXPECT_TRUE(same(out[2], kTab, true, kAlt));
    out = feed(r, kLCtrl, false, 0);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_TRUE(same(out[0], kLAlt, false, 0));
}

TEST(SwitcherRemap, MacControlTabStaysWinTab)
{
    SwitcherRemap r(SwitcherRemap::MacToPc);
    bool handled = true;
    feed(r, kTab, true, kMeta, &handled);  // Mac Control is the PC's Win key by now
    EXPECT_FALSE(handled);
}

TEST(SwitcherRemap, ResetForgetsSwitcherAfterFocusLoss)
{
    SwitcherRemap r(SwitcherRemap::PcToMac);
    feed(r, kTab, true, kAlt);
    ASSERT_TRUE(r.active());
    r.reset();
    bool handled = true;
    feed(r, kLAlt, false, 0, &handled);
    EXPECT_FALSE(handled);
}
