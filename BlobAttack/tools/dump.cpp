#include <stdio.h>
#include <stdint.h>
#define PROGMEM
#include "/home/claude/tools/atmlib-targ/src/ATMcmds.h"
#include "musicdata.h"
static void dump(FILE*f,const char*n,const uint8_t*p,size_t l){fprintf(f,"static const char %s[%zu] = {",n,l);for(size_t i=0;i<l;i++)fprintf(f,"%s%d",i?",":"",p[i]);fprintf(f,"};\n");}
int main(){FILE*f=stdout;
dump(f,"blobTitle",blobTitle,sizeof blobTitle);dump(f,"blobPlay",blobPlay,sizeof blobPlay);dump(f,"blobOver",blobOver,sizeof blobOver);
dump(f,"sfxLand",sfxLand,sizeof sfxLand);dump(f,"sfxRotate",sfxRotate,sizeof sfxRotate);dump(f,"sfxPop1",sfxPop1,sizeof sfxPop1);dump(f,"sfxPop2",sfxPop2,sizeof sfxPop2);
dump(f,"sfxSpeed",sfxSpeed,sizeof sfxSpeed);dump(f,"sfxPause",sfxPause,sizeof sfxPause);dump(f,"sfxMove",sfxMove,sizeof sfxMove);dump(f,"sfxSelect",sfxSelect,sizeof sfxSelect);dump(f,"sfxLetters",sfxLetters,sizeof sfxLetters);
return 0;}
