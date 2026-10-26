#ifndef COW_MENU_INTERNAL_H
#define COW_MENU_INTERNAL_H
#include <pango/pangocairo.h>
#include "cow/menu.h"
#define MENU_ARROW_GUTTER 14
#define MENU_CHECK_GUTTER 16
#define MENU_CHECK_SIZE 9

int menu_hotkey_fold(int);
int menu_explicit_hotkey(const char *);
int menu_auto_hotkey_for(const struct cow_menu *, const struct cow_menu_item *);
void menu_label_resolve(const struct cow_menu *, const struct cow_menu_item *, char *, size_t, int *);
bool menu_item_visible(const struct cow_menu *, const struct cow_menu_item *);
int menu_row_height(const struct cow_menu_item *, int, const struct cow_menu_style *);
int menu_icon_gutter(const struct cow_menu *, const struct cow_menu_style *);
PangoFontDescription *menu_font(const struct cow_menu_style *);
void menu_render_popup(struct cow_menu_popup *);
void menu_render_fini(void);
void menu_model_fini(void);
#endif
