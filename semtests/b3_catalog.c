/* Standalone, in-memory catalogue cases with unrelated identifiers. */
#include "private.h"
#include "public_hash.h"
#define ASSERT(x) do{if(!(x)){fprintf(stderr,"catalogue assertion %d\n",__LINE__);return 1;}}while(0)
static SemProduct match(SRun *s,unsigned i,const wchar_t *name,bool live,unsigned type)
{
    SemProduct p={0};
    swprintf(p.label,SEM_CAP(p.label),L"Steam #%u",4000000000u+i);
    memcpy(p.title,name,(wcslen(name)+1)*sizeof(*name));p.platform_type=(BYTE)type;
    sem_public_steam(s,&p,live);return p;
}
int main(void)
{
    SRun s={0};DsvmSemantic result={0};s.out=&result;
    ASSERT(public_sha[0]||public_sha[1]||public_sha[2]||public_sha[3]);
    ASSERT(sqlite3_open(":memory:",&s.public_db)==SQLITE_OK);
    ASSERT(sqlite3_exec(s.public_db,
        "CREATE TABLE steam(app, q,kind,label);"
        "INSERT INTO steam VALUES(4000000001,'Q1',1,'Studio Garden'),(4000000001,'Q1',1,'Studio-Garden'),"
        "(4000000002,'Q2',1,'Foam'),(4000000002,'Q3',1,'Foam'),(4000000003,'Q2',2,'Foam'),"
        "(4000000004,'Q4',3,'Frost'),(4000000005,'Q6',1,'Sun'),(4000000005,'Q7',2,'Dawn');"
        "CREATE TABLE subtype(app,label,kind);"
        "INSERT INTO subtype VALUES(4000000004,'Frost',5),(4000000006,'Live Lib',6),"
        "(4000000007,'Light',4),(4000000008,'Splash',7),(4000000009,'Both',5),(4000000009,'Both',10);"
        "CREATE TABLE display(name text collate nocase,package,version);"
        "CREATE TABLE app(package,version,publisher);CREATE TABLE code(code,package,version);"
        "INSERT INTO display VALUES('Prompt Desk','s.a',1),('Prompt Desk','s.b',1);"
        "INSERT INTO app VALUES('s.a',1,'Office Demo'),('s.b',1,'Office Demo');INSERT INTO code VALUES('one','s.b',1);"
        "CREATE TABLE program(name,package,developer);INSERT INTO program VALUES('PianoGlow','Example.Piano','Light Studio');",
        NULL,NULL,NULL)==SQLITE_OK);
    ASSERT(match(&s,1,L"Studio Garden",false,0).catalog==SCAT_NONE);
    ASSERT(match(&s,1,L"Studio Garden",true,0).catalog==SCAT_TITLE);
    ASSERT(match(&s,1,L"Studio Garden",true,SG_APP).catalog==SCAT_MISMATCH);
    ASSERT(match(&s,1,L"Wrong",true,0).catalog==SCAT_MISMATCH);
    ASSERT(match(&s,2,L"Foam",true,0).catalog==SCAT_AMBIGUOUS);
    ASSERT(match(&s,3,L"Foam",true,0).catalog_kind==2);
    ASSERT(match(&s,4,L"Frost",true,0).catalog==SCAT_EXTRA);
    ASSERT(match(&s,5,L"Dawn",true,0).catalog_kind==2);
    ASSERT(match(&s,5,L"Sun",true,0).catalog_kind==1);
    ASSERT(match(&s,14,L"Sun",true,0).catalog==SCAT_NONE);
    ASSERT(sem_public_program(&s,L"none",L"Prompt Desk",L"Office Demo")==SCAT_AMBIGUOUS);
    ASSERT(sem_public_program(&s,L"one",L"Prompt Desk",L"Office Demo")==SCAT_CODE);
    ASSERT(!sem_public_program(&s,L"one",L"Prompt Desk",L"Other publisher"));
    ASSERT(!sem_public_program(&s,L"one",L"Prompt Desk",L""));
    if(public_revision>=3){
        ASSERT(match(&s,4,L"Frost",true,0).store_kind==SPK_DLC);
        ASSERT(match(&s,6,L"Live Lib",true,0).store_kind==SPK_SHARED);
        ASSERT(match(&s,7,L"Light",true,0).store_kind==SPK_DEMO);
        ASSERT(match(&s,8,L"Splash",true,0).store_kind==SPK_LAUNCHER);
        ASSERT(match(&s,9,L"Both",true,0).catalog==SCAT_AMBIGUOUS);
        ASSERT(match(&s,6,L"Live Lib",false,0).catalog==SCAT_NONE);
        ASSERT(sem_public_program(&s,L"none",L"PianoGlow",L"Light Studio")==SCAT_ALTERNATE);
        ASSERT(!sem_public_program(&s,L"none",L"PianoGlow",L"Impostor"));
    }
    ASSERT(sqlite3_close(s.public_db)==SQLITE_OK);puts("Offline alias, conflicting title, platform type, program code and supplement controls passed.");
    return 0;
}
