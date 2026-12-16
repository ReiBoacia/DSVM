#include "hub.h"
#include "explorer.h"
#include <shlwapi.h>
#include <string.h>

const wchar_t *ex_path(const wchar_t *p)
{
    return p && !wcsncmp(p,L"\\\\?\\",4)?p+4:p?p:L"";
}
const wchar_t *ex_leaf(const wchar_t *p)
{
    p=ex_path(p);
    const wchar_t *s=wcsrchr(p,L'\\');
    return s && s[1]?s+1:p;
}
uint64_t ex_time(FILETIME t) {return ((uint64_t)t.dwHighDateTime<<32)|t.dwLowDateTime;}
void ex_date(uint64_t value,wchar_t *dest,size_t cap)
{
    FILETIME utc={(DWORD)value,(DWORD)(value>>32)},local; SYSTEMTIME t;
    if (!value || !FileTimeToLocalFileTime(&utc,&local) || !FileTimeToSystemTime(&local,&t)) {
        swprintf(dest,cap,L"unknown");return;
    }
    swprintf(dest,cap,L"%04u-%02u-%02u %02u:%02u:%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
}
bool ex_date_filter(const wchar_t *s,uint64_t *value)
{
    *value=0;if (!*s) return true;
    if (wcslen(s)!=10 || s[4]!=L'-' || s[7]!=L'-') return false;
    for (int i=0;i<10;i++) if (i!=4 && i!=7 && (s[i]<L'0'||s[i]>L'9')) return false;
    SYSTEMTIME t={0};FILETIME local,utc;
    t.wYear=(WORD)wcstoul(s,NULL,10);t.wMonth=(WORD)wcstoul(s+5,NULL,10);t.wDay=(WORD)wcstoul(s+8,NULL,10);
    if (!SystemTimeToFileTime(&t,&local)||!LocalFileTimeToFileTime(&local,&utc)) return false;
    *value=ex_time(utc);return true;
}
void ex_projection_free(Projection *p) {free(p->rows);*p=(Projection){0};}
void ex_data_release(DsvmAnalysis *d,LONG **owners)
{
    if(!*owners||InterlockedDecrement(*owners)==0){
        free(*owners);dsvm_analysis_free(d);
    }else *d=(DsvmAnalysis){0};
    *owners=NULL;
}
bool ex_data_share(DsvmAnalysis *dst,LONG **refs,const DsvmAnalysis *d,LONG **owners)
{
    if(!*owners){
        LONG *counter=malloc(sizeof(*counter));if(!counter)return false;
        *counter=1;*owners=counter;
    }
    InterlockedIncrement(*owners);*refs=*owners;*dst=*d;return true;
}
void ex_inventory_free(Inventory *s)
{
    free(s->tops);
    if(s->cards){for(int k=0;k<26;k++)summary_free(s->cards+k);free(s->cards);}
    free(s->scope);free(s->branches);free(s->children);free(s->groupOf);ex_data_release(&s->data,&s->owners);*s=(Inventory){0};
}
DWORD ex_index(Inventory *s)
{
    DsvmAnalysis *d=&s->data;s->first=SIZE_MAX;
    if(d->group_count && d->count){
        s->groupOf=calloc(d->count,sizeof(size_t));
        if(!s->groupOf)return ERROR_OUTOFMEMORY;
        for(size_t k=0;k<d->group_count;k++)for(size_t j=0;j<d->groups[k].count;j++){
            size_t pos=d->groups[k].members[j];
            if(pos>=d->count || d->entries[pos].paths>d->count-pos)return ERROR_INVALID_DATA;
            for(size_t i=0;i<d->entries[pos].paths;i++)s->groupOf[pos+i]=k+1;
        }
    }
    if (!d->dir_count) return 0;
    s->branches=calloc(d->dir_count,sizeof(*s->branches));
    if (!s->branches) return ERROR_OUTOFMEMORY;
    for (size_t i=0;i<d->dir_count;++i) s->branches[i].child=SIZE_MAX;
    for(size_t i=0;i<d->count;i++){
        const DsvmEntry *e=d->entries+i;
        if(e->directory>=d->dir_count || e->owner>=d->count)return ERROR_INVALID_DATA;
        Branch *br=s->branches+e->directory;br->files++;
        if(e->file.allocated_known && (!e->file.identity_known || !d->entries[e->owner].consistent))br->weak++;
    }
    /* Compact per-directory offsets. Navigation does not rewalk the inventory. */
    if(d->count){
        s->children=calloc(d->count,sizeof(*s->children));
        if(!s->children)return ERROR_OUTOFMEMORY;
        size_t base=0;
        for(size_t i=0;i<d->dir_count;i++){
            Branch *br=s->branches+i;br->begin=br->end=base;base+=(size_t)br->files;
        }
        for(size_t i=0;i<d->count;i++){
            size_t dir=d->entries[i].directory;
            if(dir>=d->dir_count)return ERROR_INVALID_DATA;
            Branch *parent=s->branches+dir;
            if(parent->end>=d->count)return ERROR_INVALID_DATA;
            s->children[parent->end++]=i;
        }
    }
    for (size_t i=d->dir_count;i--;) {
        Branch *b=&s->branches[i];size_t parent=d->dirs[i].directory.parent;
        if (parent!=SIZE_MAX && parent>=i) return ERROR_INVALID_DATA;
        size_t *head=parent==SIZE_MAX?&s->first:&s->branches[parent].child;
        b->sibling=*head;
        if(*head!=SIZE_MAX)b->ordinal=1+s->branches[*head].ordinal;
        *head=i;
        if(parent!=SIZE_MAX){s->branches[parent].files+=b->files;s->branches[parent].weak+=b->weak;}
    }
    rc_top_build(s);
    return summary_build(s);
}
static bool active(void *ctx)
{
    Browser *b=ctx;return !b->event || WaitForSingleObject(b->event,0)==WAIT_TIMEOUT;
}
static bool within(const wchar_t *path,const wchar_t *scope)
{
    if (!*scope) return true;
    path=ex_path(path);scope=ex_path(scope);
    size_t n=wcslen(scope);
    while(n && scope[n-1]==L'\\') n--;
    return n && !_wcsnicmp(path,scope,n) && (!path[n]||path[n]==L'\\');
}
static ViewRow file_row(const DsvmAnalysis *d,size_t i)
{
    const DsvmEntry *e=d->entries+i;const DsvmFile *f=&e->file;
    return (ViewRow){i,ROW_FILE,f->name,f->path,f->logical_bytes,f->allocated_bytes,ex_time(f->modified),1,0,e->format,f->allocated_known};
}
static int compare_names(const wchar_t *a,const wchar_t *b)
{
    while(*a && *a==*b){++a;++b;}
    if(!*a && !*b)return 0;
    return _wcsicmp(a,b);
}
static int by_key(const void *left,const void *right)
{
    const ViewRow *a=left,*b=right;
    if (a->key!=b->key) return a->key<b->key?-1:1;
    if(a->key==UINT64_MAX && a->known!=b->known)return a->known?-1:1;
    int c=compare_names(a->name,b->name);return c?c:wcscmp(a->path,b->path);
}
static int natural(const void *l,const void *r)
{
    const ViewRow *a=l,*b=r;
    int cmp=StrCmpLogicalW(a->name,b->name);
    if(!cmp)cmp=wcscmp(a->name,b->name);
    if(!cmp)cmp=wcscmp(a->path,b->path);
    if(!cmp && a->kind!=b->kind)return a->kind<b->kind?-1:1;
    return cmp?cmp:(a->index>b->index)-(a->index<b->index);
}
static int natural_desc(const void *a,const void *b){return natural(b,a);}
static int reverse_name(const void *a,const void *b) {return by_key(b,a);}
/* A bounded page needs only its first K items. Keep the worst row at the
 * root so an incoming row can be discarded without growing the array.
 * The heap and final sort deliberately share the same tie-breakers. */
typedef int (*RowOrder)(const void *,const void *);
static RowOrder row_order(const ViewRequest *q)
{
    if(q->page==1 && !q->filter.sort)return q->filter.asc?natural:natural_desc;
    return !q->filter.sort && !q->filter.asc?reverse_name:by_key;
}
static void replace_worst(Projection *p,ViewRow row,RowOrder cmp)
{
    if(cmp(&row,p->rows)>=0)return;
    size_t parent=0;
    while(parent<p->count/2){
        size_t child=parent*2+1;
        if(child+1<p->count && cmp(p->rows+child,p->rows+child+1)<0)++child;
        if(cmp(&row,p->rows+child)>=0)break;
        p->rows[parent]=p->rows[child];parent=child;
    }
    p->rows[parent]=row;
}
static DWORD add(Projection *p,ViewRow row,const ViewRequest *q)
{
    int sort=q->filter.sort;
    uint64_t k=sort==1?row.logical:sort==2?row.allocated:sort==3?row.modified:sort==4?row.files:0;
    row.key=sort && !q->filter.asc?UINT64_MAX-k:k;
    if ((sort==2&&!row.known)||(sort==3&&!row.modified)) row.key=UINT64_MAX;
    size_t top=q->page==2?q->filter.top:0;
    ++p->matched;
    if(q->page==2)p->matchedBytes+=q->filter.allocated?row.allocated:row.logical;
    if(top && p->count==top){
        replace_worst(p,row,row_order(q));return 0;
    }
    if (p->count==p->capacity) {
        size_t cap=p->capacity?p->capacity*2:64;
        if (cap<p->capacity || cap>SIZE_MAX/sizeof(row)) return ERROR_ARITHMETIC_OVERFLOW;
        ViewRow *v=realloc(p->rows,cap*sizeof(row));if (!v) return ERROR_OUTOFMEMORY;
        p->rows=v;p->capacity=cap;
    }
    size_t pos=p->count++;
    if(top){
        RowOrder cmp=row_order(q);
        while(pos && cmp(&row,p->rows+(pos-1)/2)>0){
            p->rows[pos]=p->rows[(pos-1)/2];pos=(pos-1)/2;
        }
    }
    p->rows[pos]=row;return 0;
}
/* Keep the largest bounded set; retain the exact combined weight of its tail. */
static void tile_add(Projection *p,ViewRow row,bool alloc)
{
    uint64_t weight=alloc?row.allocated:row.logical;
    if (alloc && !row.known) {p->unknown++;return;}
    if (!weight) {p->zeros++;return;}
    p->areaBytes+=weight;
    size_t cap=EX_TILES-1,end=p->tilesCount<cap?p->tilesCount:cap;
    Tile t={row,weight,1};
    if (end==cap) {
        if (weight>p->tiles[cap-1].weight) {Tile swap=p->tiles[cap-1];p->tiles[cap-1]=t;t=swap;}
        p->tiles[cap].weight+=t.weight;p->tiles[cap].combined++;p->tilesCount=EX_TILES;
        end=cap-1;
    } else {p->tiles[end]=t;p->tilesCount++;}
    while (end && p->tiles[end].weight>p->tiles[end-1].weight) {
        Tile swap=p->tiles[end];p->tiles[end]=p->tiles[end-1];p->tiles[--end]=swap;
    }
}
void ex_layout(const Tile *tiles,size_t n,RECT *out,RECT area)
{
    if (!n) return;
    if (n==1) {*out=area;return;}
    double total=0,sum=(double)tiles[0].weight;
    for(size_t i=0;i<n;i++) total+=(double)tiles[i].weight;
    size_t i=1;
    while(i+1<n && sum+(double)tiles[i].weight*.5<total*.5) sum+=(double)tiles[i++].weight;
    RECT a=area,b=area;double ratio=total?sum/total:0;
    if (area.right-area.left>=area.bottom-area.top) a.right=b.left=area.left+(LONG)((area.right-area.left)*ratio+.5);
    else a.bottom=b.top=area.top+(LONG)((area.bottom-area.top)*ratio+.5);
    ex_layout(tiles,i,out,a);ex_layout(tiles+i,n-i,out+i,b);
}
/* Each cut reserves integral cells for both descendants, then divides the
 * remaining space by true bytes. No visual weight enters the inventory. */
static void readable(const Tile *items,size_t n,RECT *out,RECT box,LONG side)
{
    if(n<=1){if(n)*out=box;return;}
    LONG w=box.right-box.left,h=box.bottom-box.top;
    bool horizontal=w>=h;
    LONG len=horizontal?w:h;
    size_t across=(size_t)((horizontal?h:w)/side),cells=(size_t)(len/side);
    double total=0,sum=(double)items[0].weight;
    for(size_t i=0;i<n;i++)total+=(double)items[i].weight;
    size_t k=1;
    while(k+1<n && sum+.5*(double)items[k].weight<.5*total)sum+=(double)items[k++].weight;
    size_t first=(k+across-1)/across,second=(n-k+across-1)/across;
    if(first+second>cells){
        first=cells/2;k=first*across;second=(n-k+across-1)/across;
        sum=0;for(size_t i=0;i<k;i++)sum+=(double)items[i].weight;
    }
    LONG cut=(LONG)(len*sum/total+.5);
    if(cut<(LONG)first*side)cut=(LONG)first*side;
    if(cut>len-(LONG)second*side)cut=len-(LONG)second*side;
    RECT a=box,b=box;
    if(horizontal)a.right=b.left=box.left+cut;else a.bottom=b.top=box.top+cut;
    readable(items,k,out,a,side);readable(items+k,n-k,out+k,b,side);
}
void ex_arrange(Projection *p,RECT area,bool exact)
{
    if(p->laidOut && p->exactLayout==exact && EqualRect(&area,&p->area))return;
    p->area=area;p->laidOut=true;p->exactLayout=exact;
    size_t count=p->tilesCount;
    p->shown=count==EX_TILES?count-1:count;p->grouped=(Tile){0};p->groupedFirst=SIZE_MAX;
    if(count==EX_TILES){p->grouped=p->tiles[count-1];p->groupedFirst=p->tailFirst;}
    LONG w=area.right-area.left,h=area.bottom-area.top;
    if(exact || w<16 || h<16){
        ex_layout(p->tiles,p->tilesCount,p->rects,area);return;
    }
    LONG side=16;
    while((double)side*side<.001*w*h && side<w && side<h)++side;
    size_t limit=(size_t)(w/side)*(size_t)(h/side),keep=p->shown;
    while(keep && (double)p->tiles[keep-1].weight<.001*(double)p->areaBytes)--keep;
    if(p->shown-keep<=4)keep=p->shown;
    if(count>limit && keep>=limit)keep=limit-1;
    for(size_t i=keep;i<p->shown;i++){
        p->grouped.weight+=p->tiles[i].weight;p->grouped.combined++;
        if(p->tilePos[i]<p->groupedFirst)p->groupedFirst=p->tilePos[i];
    }
    p->shown=keep;
    Tile visible[EX_TILES];
    memcpy(visible,p->tiles,keep*sizeof(*visible));
    if(p->grouped.combined)visible[keep++]=p->grouped;
    readable(visible,keep,p->rects,area,side);
}
static bool selected(const DsvmAnalysis *d,const ViewFilter *f,const ViewRow *row)
{
    if(!within(row->path,f->within))return false;
    if(row->modified<f->after || (f->before && row->modified>=f->before))return false;
    if(f->allocated && !row->known)return false;
    uint64_t size=f->allocated?row->allocated:row->logical;
    if(size<f->minimum || (*f->maximumText && size>f->maximum))return false;
    if(*f->search){
        const wchar_t *p=f->search;
        while(*p>=0x4e00 && *p<=0x9fff)++p;
        const wchar_t *path=ex_path(row->path);
        if(*p?!StrStrIW(path,f->search):!wcsstr(path,f->search))return false;
    }
    if(row->kind==ROW_DIR)return true; /* retain navigation when filtering by file type */
    const DsvmEntry *e=&d->entries[row->index];
    const wchar_t *ext=*f->extension==L'.'?f->extension+1:f->extension;
    return (!*ext || !_wcsicmp(ext,e->file.extension)) &&
        (!*f->format || (e->format<d->format_count && !_wcsicmp(f->format,d->format[e->format].name))) &&
        (!*f->usage || (e->usage<d->usage_count && !_wcsicmp(f->usage,d->usage[e->usage].name)));
}
bool ex_directory_known(const Inventory *s,size_t i)
{
    return !s->branches[i].files || s->data.dirs[i].unknown_allocation+s->branches[i].weak<s->branches[i].files;
}
const DsvmVolume *ex_volume(const Inventory *s,const wchar_t *path)
{
    if(!path)return NULL;
    path=ex_path(path);
    for(size_t i=0;i<s->data.root_count;i++){
        const DsvmVolume *v=&s->data.roots[i].volume;
        if(v->volume_space_known && *v->root && !_wcsnicmp(path,v->root,3))return v;
    }
    return NULL;
}
uint64_t ex_basis(const Inventory *s,const ViewRequest *q,const Projection *p,const ViewRow *r)
{
    if(!q->allocationMap || q->relative)return p->denominator;
    const DsvmVolume *v=ex_volume(s,r->path);
    return v?v->total:0;
}
static DWORD directories(Browser *b,const Inventory *s,const ViewRequest *q,Projection *p)
{
    const DsvmAnalysis *d=&s->data;size_t parent=q->directory;
    if (parent!=SIZE_MAX && parent>=d->dir_count) return ERROR_INVALID_INDEX;
    p->denominator=parent==SIZE_MAX?(q->allocationMap?d->unique_allocated:d->progress.logical):
        (q->allocationMap?d->dirs[parent].unique_allocated:d->dirs[parent].directory.tree_bytes);
    size_t i=parent==SIZE_MAX?s->first:s->branches[parent].child;
    for (;i!=SIZE_MAX;i=s->branches[i].sibling) {
        if (!active(b)) return ERROR_CANCELLED;
        const DsvmAnalysisDir *dir=d->dirs+i;const wchar_t *path=dir->directory.path;
        ViewRow row={i,ROW_DIR,ex_leaf(path),path,dir->directory.tree_bytes,dir->unique_allocated,
            ex_time(dir->directory.modified),s->branches[i].files,0,SIZE_MAX,ex_directory_known(s,i)};
        bool drive=q->allocationMap && !q->relative && parent==SIZE_MAX && wcslen(ex_path(path))==3;
        if(drive){
            const DsvmVolume *v=ex_volume(s,path);
            row.known=v && v->total && v->used<=v->total;
            row.allocated=row.known?v->used:0;
        }
        p->directDirs++;
        if(!selected(d,&q->filter,&row))continue;
        if(q->allocationMap && !drive)p->unknown+=(size_t)(dir->unknown_allocation+s->branches[i].weak);
        if(drive || !q->allocationMap || row.allocated || (!dir->unknown_allocation && !s->branches[i].weak))tile_add(p,row,q->allocationMap);
        DWORD e=add(p,row,q);if(e) return e;
    }
    if(parent==SIZE_MAX) return 0;
    for(size_t j=s->branches[parent].begin;j<s->branches[parent].end;j++) {
        if((j%256)==0 && !active(b)) return ERROR_CANCELLED;
        i=s->children[j];
        const DsvmEntry *entry=d->entries+i;
        p->directFiles++;ViewRow row=file_row(d,i);
        if(q->allocationMap){
            if(!entry->file.identity_known || entry->owner>=d->count || !d->entries[entry->owner].consistent)row.known=false;
            else if(entry->owner!=i)row.allocated=0;
        }
        if(!selected(d,&q->filter,&row))continue;
        tile_add(p,row,q->allocationMap);
        DWORD e=add(p,row,q);if(e) return e;
    }
    return 0;
}
static DWORD large_files(Browser *b,const Inventory *s,const ViewRequest *q,Projection *p)
{
    const DsvmAnalysis *d=&s->data;
    for(size_t i=0;i<d->count;i++){
        if((i%256)==0 && !active(b))return ERROR_CANCELLED;
        ViewRow row=file_row(d,i);
        if(!selected(d,&q->filter,&row))continue;
        DWORD err=add(p,row,q);if(err)return err;
    }
    return 0;
}
static DWORD duplicates(Browser *b,const Inventory *s,const ViewRequest *q,Projection *p)
{
    const DsvmAnalysis *d=&s->data;
    for(size_t i=0;i<d->group_count;i++) {
        if (!active(b)) return ERROR_CANCELLED;
        if(q->group!=SIZE_MAX && i!=q->group) continue;
        const DsvmGroup *g=d->groups+i;bool match=false;
        for(size_t j=0;j<g->count;j++) {
            size_t first=g->members[j];
            for(size_t k=0;k<d->entries[first].paths;k++) {
                if(!active(b)) return ERROR_CANCELLED;
                ViewRow row=file_row(d,first+k);
                if(q->group!=SIZE_MAX) {DWORD err=add(p,row,q);if(err) return err;}
                else if(selected(d,&q->filter,&row))match=true;
            }
        }
        if(match || q->group==i){
            p->matchedBytes+=g->redundant_logical+d->entries[g->members[0]].file.logical_bytes;
            p->redundantBytes+=g->redundant_logical;
        }
        if(match) {
            ViewRow row=file_row(d,g->members[0]);row.index=i;row.kind=ROW_GROUP;row.files=g->count;
            DWORD err=add(p,row,q);if(err) return err;
        }
    }
    return 0;
}
DWORD ex_project(Browser *b,const Inventory *s,const ViewRequest *q,Projection *p)
{
    if(!s->scope || (s->data.progress.phase!=DSVM_DONE && s->data.progress.phase!=DSVM_INCOMPLETE)) return ERROR_INVALID_DATA;
    DWORD err=q->page==1?directories(b,s,q,p):q->page==2?large_files(b,s,q,p):duplicates(b,s,q,p);
    if(!err && !active(b))return ERROR_CANCELLED;
    if(!err && p->count>1)qsort(p->rows,p->count,sizeof(*p->rows),row_order(q));
    /* Resolve tile positions once on the projection worker. No linear mouse hit search. */
    if(!err && q->page==1 && p->count){
        size_t n=p->tilesCount<EX_TILES?p->tilesCount:EX_TILES-1;
        for(size_t i=0;i<n;i++){
            ViewRow *tile=&p->tiles[i].row;
            int sort=q->filter.sort;
            uint64_t key=sort==1?tile->logical:sort==2?tile->allocated:sort==3?tile->modified:sort==4?tile->files:0;
            tile->key=sort && !q->filter.asc?UINT64_MAX-key:key;
            if((sort==2&&!tile->known)||(sort==3&&!tile->modified))tile->key=UINT64_MAX;
            ViewRow *row=bsearch(tile,p->rows,p->count,sizeof(*tile),row_order(q));
            if(!row)return ERROR_INVALID_DATA;
            p->tilePos[i]=(size_t)(row-p->rows);
        }
        if(p->tilesCount==EX_TILES)for(size_t j=0;j<p->count;j++){
            if((j%1024)==0 && !active(b))return ERROR_CANCELLED;
            if(q->allocationMap?(!p->rows[j].known || !p->rows[j].allocated):!p->rows[j].logical)continue;
            size_t i=0;while(i<n && p->tilePos[i]!=j)i++;
            if(i==n){p->tailFirst=j;break;}
        }
    }
    return err?err:active(b)?0:ERROR_CANCELLED;
}
