/* The shape of the picture (kes_screen.h). */
#include "kes_screen.h"

#include "kes.h"
#include "swf/swf_int.h"

#include <stdio.h>
#include <string.h>

int osk_ui_active(void);          /* ui/ui.h */
int osk_app_race_menu_open(void); /* app/app.h */

static unsigned s_w, s_h;

int kes_size_take(unsigned w, unsigned h) {
    s_w = s_h = 0;
    if ((w == 960 && h == 544) || (w == 720 && h == 408) || (w == 640 && h == 368) || (w == 480 && h == 272)) return 0;
    /* what the engine set aside for a frame and its depth has to do */
    if (w < 160 || h < 120 || w > 960 || h > w || ((w + 63u) & ~63u) * ((h + 31u) & ~31u) > 960u * 544u || w * 544u > h * 1000u) {
        printf("kes: no picture of %ux%u\n", w, h);
        return 0;
    }
    s_w = w, s_h = h;
    return 1;
}
int kes_size_is(unsigned w, unsigned h) { return s_w && w == s_w && h == s_h; }
float kes_aspect(void) { return s_w ? (float)s_w / (float)s_h : 960.f / 544.f; }
float kes_ui_height(void) { return s_w ? 960.f * (float)s_h / (float)s_w : 544.f; }

/* Twice as large as on a Vita, but 400 of the 720 lines stay in sight (KES_UI asks for another size). */
static float s_zoom = 1.f;
float kes_ui_size(void) {
    static int asked = -1;
    if (asked < 0) asked = kes_env("KES_UI", 0);
    if (asked > 0) return asked < 100 ? 1.f : asked > 250 ? 2.5f : (float)asked * 0.01f;
    const float high = kes_ui_height() / 0.75f / 400.f, most = 2.f;
    return high < 1.f ? 1.f : high < most ? high : most;
}
static float zoom_of(const char *file) {
    static const char *const as_is[] = {"bookmenu"}; /* its pages lie on a book in 3D */
    for (size_t i = 0; i < sizeof as_is / sizeof *as_is; i++)
        if (!strcmp(file, as_is[i])) return 1.f;
    return kes_ui_size();
}
void kes_ui_movie(const char *file) { s_zoom = file ? zoom_of(file) : 1.f; }
void kes_ui_rect(float w, float h, double rect[4]) {
    const float vw = w / s_zoom, all = kes_ui_height() * w / 960.f / s_zoom, vh = s_zoom > 1.f && all < h ? all : h;
    rect[0] = 0.5 * (w - vw), rect[1] = 0.5 * (h - vh), rect[2] = vw, rect[3] = vh;
}
float kes_ui_wide(void) { return 1280.f / kes_ui_size(); }
float kes_ui_cut(void) {
    const float cut = 360.f - kes_ui_height() / 1.5f / kes_ui_size();
    return kes_ui_size() > 1.f && cut > 0.f ? cut : 0.f;
}

/* The original locks its lists and panels to the edges, but no bottom bar: they fit every television as they are. Here they are moved
 * by as little as brings their box (x0 .. x1, y0 .. y1 of the stage; 0, 0: not that way) inside, or first made as small as it takes. */
static const struct { const char *file, *path; short x0, x1, y0, y1, shrink; } k_fit[] = {
    {"inventorymenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"inventorymenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"inventorymenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"magicmenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"magicmenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"magicmenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"containermenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"containermenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"containermenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"bartermenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"bartermenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"bartermenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"giftmenu", "Menu_mc.BottomBar_mc", 0, 0, 645, 720, 0},
    {"giftmenu", "Menu_mc.InventoryLists_mc", 0, 0, 45, 720, 0}, /* its last row stands on the bar */
    {"giftmenu", "Menu_mc.ItemCardFadeHolder_mc", 0, 0, 410, 700, 0},
    {"craftingmenu", "Menu.BottomBarInfo", 0, 0, 647, 722, 0},
    {"craftingmenu", "Menu.InventoryLists", 0, 0, 45, 720, 0},
    {"craftingmenu", "Menu.ItemInfoHolder", 0, 0, 410, 720, 0},
    {"craftingmenu", "Menu.MenuNameHolder", 0, 0, 17, 72, 0},
    {"craftingmenu", "Menu.MenuDescriptionHolder", 0, 0, 38, 134, 0},
    {"tweenmenu", "TweenMenu_mc.BottomBarTweener_mc.BottomBar_mc.DateText", 904, 1204, 0, 0, 0},
    {"quest_journal", "QuestJournalFader.Menu_mc.BottomBar.DateText", 893, 1193, 0, 0, 0},
    {"quest_journal", "QuestJournalFader.Menu_mc.BottomBar.ButtonRect", 89, 369, 0, 0, 0},
    {"map", "Bottom", 86, 1194, 0, 0, 1}, /* where kes_ui_step does not give it two rows */
    {"trainingmenu", "TrainingMenuObj", 0, 0, 460, 700, 0},
    {"statsmenu", "StatsMenuBaseInstance.BottomBarInstance", 165, 1170, 645, 720, 1},
    {"statsmenu", "StatsMenuBaseInstance.DescriptionCardInstance", 278, 1002, 554, 720, 0},
    {"statsmenu", "StatsMenuBaseInstance.TopPlayerInfo", 221, 1059, 33, 83, 0},
};
static double get(SwfPlayer *p, SwfVal o, const char *k) { return swf_tonum(p, swf_get(p, o, k)); }
static double s_aside; /* the categories of an item menu: 0 there, 1 gone aside */
void kes_ui_fit(SwfPlayer *p, const char *file) {
    s_aside = 0;
    if (s_zoom <= 1.f) return;
    double seen[4];
    kes_ui_rect(1280.f, 720.f, seen);
    if (!strcmp(file, "dialoguemenu") && KES_TALK_X > 0.f) {
        const SwfVal talk = swf_path(p, "DialogueMenu_mc"), leave = swf_get(p, talk, "ExitButton");
        swf_set(p, talk, "_x", swf_num(get(p, talk, "_x") - KES_TALK_X)), swf_set(p, talk, "_y", swf_num(get(p, talk, "_y") - KES_TALK_Y));
        swf_set(p, leave, "_x", swf_num(get(p, leave, "_x") + KES_TALK_X)), swf_set(p, leave, "_y", swf_num(get(p, leave, "_y") + KES_TALK_Y));
    }
    if (!strcmp(file, "tweenmenu") && kes_ui_wide() < 900.f) { /* the lowest word above the bar */
        swf_set(p, swf_path(p, "TweenMenu_mc"), "_y", swf_num(360 - 22)); /* not only its words: those grow by its timeline */
        swf_set(p, swf_path(p, "TweenMenu_mc.BottomBarTweener_mc.BottomBar_mc"), "_y", swf_num(35 + 22));
    }
    const double left = seen[0] + 23, right = seen[0] + seen[2] - 23, top = seen[1], bottom = seen[1] + seen[3];
    for (size_t i = 0; i < sizeof k_fit / sizeof *k_fit; i++) {
        if (strcmp(file, k_fit[i].file)) continue;
        const SwfVal part = swf_path(p, k_fit[i].path);
        double x0 = k_fit[i].x0, x1 = k_fit[i].x1, x = swf_tonum(p, swf_get(p, part, "_x")), y = swf_tonum(p, swf_get(p, part, "_y"));
        if (x != x || y != y) continue; /* no such part */
        if (k_fit[i].shrink && x1 - x0 > right - left) {
            const double by = (right - left) / (x1 - x0);
            swf_set(p, part, "_xscale", swf_num(100 * by)), swf_set(p, part, "_yscale", swf_num(100 * by));
            const double from = get(p, swf_get(p, part, "_parent"), "_x"), of = from == from ? from : 0; /* the boxes are the stage's, _x is not */
            x = left - of - (x0 - of - x) * by, x0 = left, x1 = right;
        }
        if (x1 > 0) x += x0 < left ? left - x0 : x1 > right ? right - x1 : 0;
        if (k_fit[i].y1) y += k_fit[i].y1 > bottom ? bottom - k_fit[i].y1 : k_fit[i].y0 < top ? top - k_fit[i].y0 : 0;
        swf_set(p, part, "_x", swf_num(x)), swf_set(p, part, "_y", swf_num(y));
    }
}
/* Where less than 900 of the 1280 are seen, the categories, the list and the item's card do not fit beside each other: the categories
 * go aside while the list is used, the card is drawn a little smaller, and the bottom bar gets a second row for the buttons. */
static const struct Items { const char *file, *lists, *card, *bar, *info; } k_items[] = {
    {"inventorymenu", "Menu_mc.InventoryLists_mc", "Menu_mc.ItemCardFadeHolder_mc", "Menu_mc.BottomBar_mc", "PlayerInfoCard_mc"},
    {"magicmenu", "Menu_mc.InventoryLists_mc", "Menu_mc.ItemCardFadeHolder_mc", "Menu_mc.BottomBar_mc", "PlayerInfoCard_mc"},
    {"containermenu", "Menu_mc.InventoryLists_mc", "Menu_mc.ItemCardFadeHolder_mc", "Menu_mc.BottomBar_mc", "PlayerInfoCard_mc"},
    {"bartermenu", "Menu_mc.InventoryLists_mc", "Menu_mc.ItemCardFadeHolder_mc", "Menu_mc.BottomBar_mc", "PlayerInfoCard_mc"},
    {"giftmenu", "Menu_mc.InventoryLists_mc", "Menu_mc.ItemCardFadeHolder_mc", "Menu_mc.BottomBar_mc", "PlayerInfoCard_mc"},
    {"craftingmenu", "Menu.InventoryLists", "Menu.ItemInfoHolder", "Menu.BottomBarInfo", "PlayerInfoCard_mc"},
};
#define ASIDE 228. /* the categories' width */
#define CARD 0.87  /* what the card is drawn at, 424 wide */
static const struct Items *items_of(const char *file) {
    if (s_zoom <= 1.f || kes_ui_wide() >= 900.f) return NULL;
    for (size_t i = 0; i < sizeof k_items / sizeof *k_items; i++)
        if (!strcmp(file, k_items[i].file)) return &k_items[i];
    return NULL;
}
static void put(SwfPlayer *p, SwfVal o, double x, double y, double size) {
    if (o.t != SWF_OBJ) return;
    swf_set(p, o, "_x", swf_num(x)), swf_set(p, o, "_y", swf_num(y));
    if (size > 0) swf_set(p, o, "_xscale", swf_num(size)), swf_set(p, o, "_yscale", swf_num(size));
}
/* The journal's frame, whose text is as large as everywhere: its two halves closer to each other, the lines shorter. */
#define JOURNAL "QuestJournalFader.Menu_mc"
#define SYSTEM JOURNAL ".SystemFader.Page_mc"
#define QUESTS JOURNAL ".QuestsFader.Page_mc"
#define STATS JOURNAL ".StatsFader.Page_mc"
static void journal(SwfPlayer *p, const double seen[4]) {
    const double x = seen[0], y = seen[1], w = seen[2], h = seen[3], page = h - 91; /* the pages' height; 490 on a television */
    static const struct { const char *path; short x, y, size; } k_part[] = {
        {SYSTEM ".CategoryList_mc", -50, -8, 0}, {SYSTEM ".SettingsPanel", 205, 40, 0}, {SYSTEM ".OptionsListsPanel", 203, 5, 0},
        {SYSTEM ".InputMappingPanel", 203, 5, 0}, {SYSTEM ".PCQuitPanel", 205, 130, 0}, {SYSTEM ".ConfirmPanel", 229, 262, 85},
        {SYSTEM ".ErrorText", 97, 280, 0}, {SYSTEM ".SaveLoadPanel", 203, 20, 0}, {SYSTEM ".SaveLoadPanel.ScreenshotHolder", 215, 0, 80},
        {SYSTEM ".SaveLoadPanel.PlayerInfoText", 212, 124, 80}, {SYSTEM ".HelpListPanel", 205, 5, 90}, {SYSTEM ".HelpListPanel.List_mc.scrollbar", 440, 15, 0},
        {SYSTEM ".HelpTextPanel", 203, 5, 68}, {SYSTEM ".VersionText", 3, 312, 0},
        {STATS ".CategoryList_mc", -50, 14, 0}, {STATS ".StatsList_mc", 190, 4, 80},
        {QUESTS ".TitleList_mc", -28, -58, 0}, {QUESTS ".questTitleText", 340, 4, 80}, {QUESTS ".questTitleEndpieces", 426, 0, 70},
        {QUESTS ".questDescriptionText", 240, 32, 80}, {QUESTS ".NoQuestsText", 0, 150, 75},
    };
    const SwfVal frame = swf_path(p, JOURNAL ".instance1"), help = swf_path(p, JOURNAL ".TabButtonHelp");
    put(p, frame, x, y + 1, 0);
    swf_set(p, frame, "_xscale", swf_num(100 * w / 966)), swf_set(p, frame, "_yscale", swf_num(100 * (h - 51) / 546));
    static const char *const tab[] = {JOURNAL ".QuestsTab", JOURNAL ".StatsTab", JOURNAL ".SystemTab"};
    static const double at[] = {0.229, 0.504, 0.777};
    for (int i = 0; i < 3; i++) put(p, swf_path(p, tab[i]), x + w * at[i] - 78, y + 2, 0);
    put(p, help, x + 4, y + 3, 80);
    const Clip *both = as_clip(help);
    if (both && both->nkid > 1) both->kid[1]->m[4] = (float)((w - 32) / 0.8);
    static const char *const fader[] = {JOURNAL ".SystemFader", JOURNAL ".QuestsFader", JOURNAL ".StatsFader"};
    for (int i = 0; i < 3; i++) put(p, swf_path(p, fader[i]), x + 3, y + 41, 0);
    put(p, swf_path(p, JOURNAL ".BottomBar"), 0, y + h + 15, 0);
    for (size_t i = 0; i < sizeof k_part / sizeof *k_part; i++) put(p, swf_path(p, k_part[i].path), k_part[i].x, k_part[i].y, k_part[i].size);
    put(p, swf_path(p, SYSTEM ".SystemDivider"), 185, 0, 0), swf_set(p, swf_path(p, SYSTEM ".SystemDivider"), "_yscale", swf_num(100 * page / 490));
    put(p, swf_path(p, QUESTS ".Divider"), 226, 0, 0), swf_set(p, swf_path(p, QUESTS ".Divider"), "_yscale", swf_num(100 * page / 490));
    const Clip *ask = as_clip(swf_path(p, SYSTEM ".ConfirmPanel.ConfirmText"));
    static int dim;
    static const char *const under_it[] = {SYSTEM ".SaveLoadPanel", SYSTEM ".PCQuitPanel", SYSTEM ".OptionsListsPanel", SYSTEM ".InputMappingPanel"};
    if (ask && (ask->mul[3] > 0.01f || dim)) {
        dim = ask->mul[3] > 0.01f;
        for (int i = 0; i < 4; i++) {
            Clip *c = as_clip(swf_path(p, under_it[i]));
            if (c) c->mul[3] = 1.f - 0.8f * ask->mul[3];
        }
    }
    const Clip *stats = as_clip(swf_path(p, STATS)); /* its divider has no name */
    for (u32 i = 0; stats && i < stats->nkid; i++)
        if (stats->kid[i]->kind == 1) stats->kid[i]->m[3] = (float)(page / 490), stats->kid[i]->m[4] = -62;
    const SwfVal text = swf_path(p, QUESTS ".questDescriptionText"); /* the objectives stand under it */
    swf_set(p, text, "_width", swf_num(387));
    const double under = 32 + 0.8 * get(p, text, "textHeight") + 8;
    put(p, swf_path(p, QUESTS ".objectivesHeader"), 288, under, 66), put(p, swf_path(p, QUESTS ".objectiveList"), 234, under + 34, 80);
    for (int i = 0; i < 12; i++) {
        char name[80];
        snprintf(name, sizeof name, QUESTS ".objectiveList.Entry%d.textField", i), swf_set(p, swf_path(p, name), "_width", swf_num(470));
        snprintf(name, sizeof name, QUESTS ".TitleList_mc.List_mc.Entry%d", i + 4); /* none below the frame */
        const SwfVal row = swf_path(p, name);
        if (row.t == SWF_OBJ && get(p, row, "_y") - 58 + 26 > page) swf_set(p, row, "_visible", swf_bool(0));
        snprintf(name, sizeof name, STATS ".StatsList_mc.Entry%d.valueText", i), swf_set(p, swf_path(p, name), "_x", swf_num(262));
    }
}
/* Skills: the three meters stand under their names, the race beside the name, and a long description goes up a line. */
#define SKILLS "StatsMenuBaseInstance"
#define METERS SKILLS ".BottomBarInstance.BottomBarPlayerInfoInstance.PlayerInfoCardInstance"
static int s_asked; /* the question which attribute to raise lies over the skills */
static void skills(SwfPlayer *p, const double seen[4]) {
    static const char *const part[3][3] = {{".MagickaTextInstance", ".magicValue", ".MagickaMeterInstance"},
                                           {".HealthTextInstance", ".healthValue", ".HealthMeterInstance"},
                                           {".StaminaTextInstance", ".enduranceValue", ".StaminaMeterInstance"}};
    const double up = seen[1] + seen[3] - 720;
    put(p, swf_path(p, SKILLS ".BottomBarInstance"), -658, 285 + up, 100);
    swf_set(p, swf_path(p, SKILLS ".AnimatingSkillTextInstance"), "_y", swf_num(280 + up)); /* the names, clear of the bar and of what is said about them */
    for (int i = 0; i < 3; i++) {
        const double x = seen[0] + 0.5 * (seen[2] - 590) + 214 * i - 1283.7;
        static const short dx[] = {-6, 74, 138}, y[] = {-26, -29, 10};
        for (int k = 0; k < 3; k++) {
            char name[160];
            snprintf(name, sizeof name, METERS "%s", part[i][k]), put(p, swf_path(p, name), x + dx[k], y[k], 0);
        }
    }
    const Clip *meters = as_clip(swf_path(p, METERS)); /* the frames around them are one drawing */
    for (u32 i = 0; meters && i < meters->nkid; i++)
        if (meters->kid[i]->kind == 1) meters->kid[i]->visible = 0;
    const SwfVal name = swf_path(p, SKILLS ".TopPlayerInfo.FirstLastLabel"), race = swf_path(p, SKILLS ".TopPlayerInfo.RacevalueLabel");
    const double wide = get(p, name, "textWidth");
    swf_set(p, swf_path(p, SKILLS ".TopPlayerInfo.NameLabel"), "_visible", swf_bool(0)), swf_set(p, swf_path(p, SKILLS ".TopPlayerInfo.RaceLabel"), "_visible", swf_bool(0));
    put(p, name, -379, 8.2, 0), put(p, race, -365 + (wide == wide ? wide : 0), 10.1, 0);
    swf_set(p, race, "_visible", swf_bool(wide < 160));
    const SwfVal text = swf_path(p, SKILLS ".DescriptionCardInstance.CardDescriptionTextInstance");
    const int perk = swf_path(p, SKILLS ".DescriptionCardInstance.SkillRequirementText").t == SWF_OBJ;
    swf_set(p, swf_path(p, METERS), "_visible", swf_bool(!perk));
    swf_set(p, text, "_visible", swf_bool(!s_asked)), s_asked -= s_asked > 0;
    swf_set(p, swf_path(p, SKILLS ".AddPerkTextInstance"), "_y", swf_num(seen[1] + 77 - 360));
    if (perk) { /* what a perk does and needs: in the bar, instead of the meters */
        swf_set(p, text, "_width", swf_num(655)), swf_set(p, text, "_x", swf_num(-111));
        const int lines = get(p, text, "textHeight") > 34 ? 2 : 1;
        const double size = lines > 1 ? 0.82 : 0.9, higher = lines > 1 ? 9 : 23;
        put(p, swf_path(p, SKILLS ".DescriptionCardInstance"), -216.5 * size, seen[1] + seen[3] - (lines > 1 ? 70 : 66) - 360 - 95.8 * size, 100 * size);
        static const struct { const char *name; double y; } k_need[] = {
            {SKILLS ".DescriptionCardInstance.SkillRequirementText", 157}, {SKILLS ".DescriptionCardInstance.secondSkill", 180.3},
            {SKILLS ".DescriptionCardInstance.firstSkillval", 176.8}, {SKILLS ".DescriptionCardInstance.secondSkillval", 176.8}};
        for (int i = 0; i < 4; i++) swf_set(p, swf_path(p, k_need[i].name), "_y", swf_num(k_need[i].y - higher));
        const Clip *card = as_clip(swf_path(p, SKILLS ".DescriptionCardInstance"));
        for (u32 i = 0; card && i < card->nkid; i++)
            if (card->kid[i]->kind == 2) card->kid[i]->visible = 0; /* the line between them */
        return;
    }
    swf_set(p, text, "_width", swf_num(594)), swf_set(p, text, "_x", swf_num(-360));
    const double more = get(p, text, "textHeight") - 34;
    swf_set(p, swf_path(p, SKILLS ".DescriptionCardInstance"), "_y", swf_num(163.4 + up - (more > 0 ? more : 0)));
}
/* The map: its buttons in two rows. */
static void map(SwfPlayer *p, const double seen[4]) {
    put(p, swf_path(p, "Bottom"), seen[0], seen[1] + seen[3] - 9, 92);
    static const struct { const char *path; short x, y; } k_at[] = {
        {"Bottom.LocalMapButton", 45, -56}, {"Bottom.JournalButton", 225, -56}, {"Bottom.LeftButton", 370, -56}, {"Bottom.DateText", 382, -26},
        {"Bottom.PlayerLocButton", 45, -26}, {"Bottom.RightButton", 235, -26},
    };
    for (size_t i = 0; i < sizeof k_at / sizeof *k_at; i++) put(p, swf_path(p, k_at[i].path), k_at[i].x, k_at[i].y, 0);
}
static int s_craft; /* the item menu that was drawn last is a workbench's */
void kes_ui_step(SwfPlayer *p, const char *file) {
    if (!strcmp(file, "bookmenu") && kes_ui_size() > 1.f) /* its buttons as large as everywhere */
        put(p, swf_path(p, "BottomBar.ButtonRect"), 43 - 28 * kes_ui_size(), -32, 100 * kes_ui_size());
    if (!strcmp(file, "levelupmenu")) s_asked = 3;
    const struct Items *m = items_of(file);
    if (s_zoom > 1.f && kes_ui_wide() < 900.f) {
        double seen[4];
        kes_ui_rect(1280.f, 720.f, seen);
        if (!strcmp(file, "quest_journal")) journal(p, seen);
        if (!strcmp(file, "statsmenu")) skills(p, seen);
        if (!strcmp(file, "map")) map(p, seen);
        if (!strcmp(file, "lockpickingmenu")) /* the skill and the picks above the buttons */
            swf_set(p, swf_path(p, "LockpickingMenu_mc.BottomBar_mc.InfoRect_mc"), "_y", swf_num(-37.5 - 14)),
                swf_set(p, swf_path(p, "LockpickingMenu_mc.BottomBar_mc.ButtonRect_mc"), "_y", swf_num(-32.5 + 14));
    }
    if (!m) return;
    double seen[4];
    kes_ui_rect(1280.f, 720.f, seen);
    const SwfVal lists = swf_path(p, m->lists), card = swf_path(p, m->card), bar = swf_path(p, m->bar);
    const int state = (int)get(p, lists, "iCurrentState"), items = state == 2 || state == 5; /* TWO_PANELS, TRANSITIONING_TO_TWO_PANELS */
    s_aside += items ? 0.125 : -0.125;
    s_aside = s_aside < 0 ? 0 : s_aside > 1 ? 1 : s_aside;
    const double aside = ASIDE * s_aside * s_aside * (3 - 2 * s_aside), right = seen[0] + seen[2];
    const int magic = !strcmp(file, "magicmenu"), craft = !strcmp(file, "craftingmenu"); /* magic has its lists on the right */
    s_craft = craft;
    swf_set(p, lists, "_x", swf_num(magic ? right - 2 + aside : seen[0] + 3 - aside));
    swf_set(p, card, "_xscale", swf_num(100 * CARD)), swf_set(p, card, "_yscale", swf_num(100 * CARD));
    swf_set(p, card, "_x", swf_num(magic ? seen[0] + 8 : right - 8 - 424 * CARD));
    swf_set(p, card, "_y", swf_num(seen[1] + seen[3] - (craft ? 282 : magic ? 272 : 252)));
    swf_set(p, swf_get(p, bar, m->info), "_y", swf_num(4));
    if (craft) { /* what the bench is for: beside the categories, in narrower lines */
        const SwfVal about = swf_path(p, "Menu.MenuDescriptionHolder"), text = swf_path(p, "Menu.MenuDescription"), more = swf_path(p, "Menu.AdditionalDescription");
        swf_set(p, more, "_width", swf_num(440)), swf_set(p, more, "_x", swf_num(-64));
        swf_set(p, text, "_width", swf_num(500)), swf_set(p, text, "_x", swf_num(-500));
        swf_set(p, about, "_xscale", swf_num(78)), swf_set(p, about, "_yscale", swf_num(78));
        swf_set(p, about, "_x", swf_num(right - 8)), swf_set(p, about, "_y", swf_num(seen[1] + 10));
    }
    for (int i = 0; i < 6; i++) {
        char name[16];
        snprintf(name, sizeof name, "Button%d", i);
        const SwfVal b = swf_get(p, bar, name);
        if (b.t == SWF_OBJ) swf_set(p, b, "_y", swf_num(36));
    }
}
#define ITEM_TAN (272.f / 3750.f) /* ui_model.c: the item camera's half height / distance */
void kes_ui_item(float pos[3], float *size, int magic) { /* above its card, and not much larger than the room there */
    if (kes_ui_wide() >= 900.f) return;
    const float wide = 500.f * ITEM_TAN / kes_ui_size() * 960.f / 544.f; /* from the middle to the edge, where it is */
    const float high = wide / kes_aspect(), room = high / (500.f * ITEM_TAN * 0.588f); /* 1 on a 3 : 2 screen, less on a wide one */
    pos[0] = magic ? 0.4f * wide : -0.4f * wide, pos[2] = (s_craft ? 0.6f : 0.62f) * high, *size *= (magic ? 0.62f : s_craft ? 0.42f : 0.45f) * (room < 1.f ? room : 1.f);
}
float kes_ui_book(void) { /* until it fills the width, where there is the height for it */
    const float room = kes_ui_height() / 544.f, size = kes_ui_size() < room ? kes_ui_size() : room;
    return size < 1.2f ? size : 1.2f;
}
float kes_ui_over(void) {
    const float over = kes_ui_height() / 544.f / zoom_of("map");
    return over > 1.f ? over : 1.f;
}

static float s_prompt[4]; /* x0, y0, x1, y1; as large as it is now, its last lines reach where the things below begin */
void kes_prompt(const float *first, size_t stride, unsigned n) {
    float r[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    for (unsigned i = 0; i < n; i++) {
        const float *q = (const float *)((const char *)first + i * stride);
        if (q[0] < r[0]) r[0] = q[0];
        if (q[1] < r[1]) r[1] = q[1];
        if (q[0] + q[2] > r[2]) r[2] = q[0] + q[2];
        if (q[1] + q[3] > r[3]) r[3] = q[1] + q[3];
    }
    memcpy(s_prompt, r, sizeof r);
}

/* In a menu everything stays together in the middle, and what is wide and reaches the sheet's upper or lower edge (shades), or goes
 * from one to the other (panels, their lines), goes on to the screen's. In play there are only the few things of the HUD: those above
 * go up, those below go down. */
void kes_place(float *xy, size_t stride, int fixed) {
    const float z = s_zoom, extra = kes_ui_height() - 544.f * z;
#define V(i) ((float *)((char *)xy + (i) * stride))
    if (extra < 1.f) { /* the menu's stage reaches beyond the screen */
        if (z > 1.f)
            for (int i = 0; i < 4; i++) V(i)[0] = 480.f + (V(i)[0] - 480.f) * z, V(i)[1] = V(i)[1] * z + 0.5f * extra;
        return;
    }
    float x0 = V(0)[0], x1 = x0, y0 = V(0)[1], y1 = y0;
    for (int i = 1; i < 4; i++) {
        const float x = V(i)[0], y = V(i)[1];
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    float move = 0.5f * extra;
    const float middle = 0.5f * (y0 + y1);
    const int wide = !fixed && (x1 - x0 > 200.f || (y0 < 4.f && y1 > 540.f)), menu = z > 1.f || osk_ui_active() || osk_app_race_menu_open();
    if (!menu && !(wide && y1 - y0 > 400.f)) {
        const int prompt = x0 > s_prompt[0] - 1.f && y0 > s_prompt[1] - 1.f && x1 < s_prompt[2] + 1.f && y1 < s_prompt[3] + 1.f;
        if (!prompt) move = middle < 150.f ? 0.f : middle > 400.f ? extra : move;
    }
    for (int i = 0; i < 4; i++) {
        float *y = &V(i)[1];
        if (wide && *y < 4.f) *y = *y < 0.f ? *y * z : 0.f;
        else if (wide && *y > 540.f) *y = (*y < 544.f ? 544.f : *y) * z + extra;
        else *y = *y * z + move;
        V(i)[0] = 480.f + (V(i)[0] - 480.f) * z;
    }
#undef V
}
