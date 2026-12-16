#ifndef DSVM_HUB_H
#define DSVM_HUB_H
#include "semantic_ui.h"
#define RW(z,e) ex_word(a,L##z,L##e)
typedef struct {
    uint64_t used[26],total,free,occupied;
    int present,known,missing,duplicates;
    bool overflow;
} RcTotals;
RcTotals rc_totals(const App *);
uint64_t rc_denominator(const App *);
void rc_status(const App *,const RcLast *,wchar_t *,size_t);
int rc_drawer_left(const App *);
int rc_side(const App *);
const wchar_t *rc_title(const App *,int);
void rc_sidebar(Canvas *,int);
int rc_header(Canvas *,int,int,int,const wchar_t *);
int rc_overview(Canvas *,int,int,int);
int rc_files(Canvas *,int,int,int);
int rc_clean(Canvas *,int,int,int);
int rc_acceleration(Canvas *,int,int,int);
void rc_overlay(Canvas *);
void rc_close(App *);
bool rc_dispatch(App *,int);
bool rc_key(App *,WPARAM,bool);
bool rc_wheel(App *,int);
void rc_release(App *);
void rc_slices_build(SmSet *,HANDLE);
void rc_slices_attach(App *);
void rc_slices_free(RcSlices **);
int rc_cards(Canvas *,int,int,int);
bool rc_slice_action(App *,int);
void sm_slice(App *,int,int,unsigned);
void sm_choose_mode(App *,int);
void rc_top_destroy(RcTop *);
void rc_top_build(Inventory *);
void rc_top_observe(App *,const Inventory *);
void rc_top_clear(App *,int);
void rc_probe_pack(App *);
void rc_result_status(const App *,const DsvmSemantic *,wchar_t *,size_t);
void rc_last(App *,const SemPanel *);
void rc_ledger_build(SmSet *,HANDLE);
void rc_ledger_free(RcLedger *);
void rc_invalidate(App *,bool);
void rc_search_change(App *);
void rc_sync_edit(App *);
void sm_show_card(App *,uint32_t);
bool rc_jump(App *,const RcFolder *);
void rc_hardware(const App *,const DiskInfo *,wchar_t *,size_t);
COLORREF rc_color(const Theme *,int);
COLORREF rc_blend(COLORREF,COLORREF,int);
void rc_percent(uint64_t,uint64_t,wchar_t *,size_t);
void rc_link(Canvas *,int,int,int,int,int,const wchar_t *,bool);
void rc_glyph(Canvas *,int,int,int,wchar_t,COLORREF);
void rc_track(Canvas *,int,int,int,int,double,COLORREF);
int rc_tabs(Canvas *,int,int,int,int,const int *,const wchar_t *const *,int);
void rc_card_label(const App *,const SmSet *,const RcCard *,wchar_t *,size_t,wchar_t *,size_t);
void rc_draw_card(Canvas *,int,int,int,int,const wchar_t *,const wchar_t *,const wchar_t *,double,COLORREF,bool);
bool rc_choose_rank(App *,int);
int rc_group_detail(Canvas *,int,int,int);
int rc_rank_detail(Canvas *,int,int,int);
int rc_disk_detail(Canvas *,int,int,int);
void rc_order(App *);
void rc_free_ring(App *);
void rc_free_results(App *);
#endif
