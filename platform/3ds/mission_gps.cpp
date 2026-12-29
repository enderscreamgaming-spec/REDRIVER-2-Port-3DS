#include "driver2.h"
#include "C/dr2roads.h"
#include "C/mission.h"
#include "C/players.h"
#include "C/cars.h"
#include "C/main.h"
#include "C/system.h"
#include "C/overmap.h"
#include "C/glaunch.h"
#include "gps_path.h"
#include <stdint.h>

extern void WorldToOverheadMapPositions(VECTOR*,VECTOR*,int,char,int);
extern "C" void R2_3DS_Trace(const char*,...);
static R2GpsNode nodes[R2GpsSearch::Capacity];
static R2GpsSearch search;
static VECTOR points[512],source,destination;
static int pointCount=0,ns,nc,nj,total,build=0,phase=0,scan=0,startNode,goalNode,fallbackStart;
static int reportedTarget=-1;
static int mission=-1,city=-1,targetId=-1,clockFrame=0,nextUpdate=0;
static int64_t nearestStart,nearestGoal;

static int Dense(int id) {
    if(id>=0 && id<ns) return id;
    if((id&~8191)==0x4000 && (id&8191)<nc) return ns+(id&8191);
    if((id&~8191)==0x2000 && (id&8191)<nj) return ns+nc+(id&8191);
    return -1;
}
static int64_t D2(int x,int z,int a,int b) {
    int64_t dx=(int64_t)x-a,dz=(int64_t)z-b;return dx*dx+dz*dz;
}
static VECTOR Point(int x,int z) { VECTOR p={x,0,z,0};return p; }
static VECTOR CurvePoint(int index,int angle) {
    const DRIVER2_CURVE& c=Driver2CurvesPtr[index];
    int radius=(unsigned char)c.inside*1024+ROAD_LANES_COUNT(&c)*512;
    return Point(c.Midx+(int)(((int64_t)radius*RSIN(angle))>>12),
                 c.Midz+(int)(((int64_t)radius*RCOS(angle))>>12));
}
static void Ends(int n,VECTOR& a,VECTOR& b) {
    if(n<ns) {
        const DRIVER2_STRAIGHT& s=Driver2StraightsPtr[n];
        int dx=(int)(((int64_t)s.length*RSIN(s.angle))>>13);
        int dz=(int)(((int64_t)s.length*RCOS(s.angle))>>13);
        a=Point(s.Midx-dx,s.Midz-dz);b=Point(s.Midx+dx,s.Midz+dz);
    } else {const DRIVER2_CURVE& c=Driver2CurvesPtr[n-ns];a=CurvePoint(n-ns,c.start);b=CurvePoint(n-ns,c.end);}
}
static void BuildNode(int n) {
    const short* links;
    if(n<ns) {
        const DRIVER2_STRAIGHT& s=Driver2StraightsPtr[n];nodes[n].x=s.Midx;nodes[n].z=s.Midz;links=s.ConnectIdx;
    } else if(n<ns+nc) {
        const DRIVER2_CURVE& c=Driver2CurvesPtr[n-ns];
        VECTOR p=CurvePoint(n-ns,c.start+((c.end-c.start)&4095)/2);
        nodes[n].x=p.vx;nodes[n].z=p.vz;links=c.ConnectIdx;
    } else {
        links=Driver2JunctionsPtr[n-ns-nc].ExitIdx;
        VECTOR ends[8];int count=0;
        for(int e=0;e<4;e++) {int k=Dense(links[e]);if(k>=0 && k<ns+nc) {Ends(k,ends[count],ends[count+1]);count+=2;}}
        int best=0;int64_t scoreBest=INT64_MAX;
        for(int c=0;c<count;c++) {
            int64_t score=0;
            for(int e=0;e<count;e+=2) {
                int64_t a=D2(ends[c].vx,ends[c].vz,ends[e].vx,ends[e].vz),b=D2(ends[c].vx,ends[c].vz,ends[e+1].vx,ends[e+1].vz);
                score+=a<b ? a:b;
            }
            if(score<scoreBest) {scoreBest=score;best=c;}
        }
        int64_t x=0,z=0;
        for(int e=0;e<count;e+=2) {
            int p=D2(ends[best].vx,ends[best].vz,ends[e].vx,ends[e].vz)<=D2(ends[best].vx,ends[best].vz,ends[e+1].vx,ends[e+1].vz) ? e:e+1;
            x+=ends[p].vx;z+=ends[p].vz;
        }
        nodes[n].x=count ? x/(count/2):0;nodes[n].z=count ? z/(count/2):0;
    }
    for(int e=0;e<4;e++) nodes[n].links[e]=Dense(links[e]);
}
static int64_t RoadDistance(int n,const VECTOR& p) {
    VECTOR a,b;Ends(n,a,b);
    if(n>=ns) {
        int64_t best=D2(p.vx,p.vz,a.vx,a.vz);
        const DRIVER2_CURVE& c=Driver2CurvesPtr[n-ns];
        for(int i=1;i<=8;i++) {VECTOR q=CurvePoint(n-ns,c.start+((c.end-c.start)&4095)*i/8);int64_t d=D2(p.vx,p.vz,q.vx,q.vz);if(d<best) best=d;}
        return best;
    }
    int64_t dx=(int64_t)b.vx-a.vx,dz=(int64_t)b.vz-a.vz,len=dx*dx+dz*dz;
    int64_t dot=((int64_t)p.vx-a.vx)*dx+((int64_t)p.vz-a.vz)*dz;
    if(dot<0) dot=0;if(dot>len) dot=len;
    return D2(p.vx,p.vz,a.vx+(len ? dx*dot/len:0),a.vz+(len ? dz*dot/len:0));
}
static void Push(VECTOR p) {if(pointCount<512) points[pointCount++]=p;}
static void FinishPath() {
    static int path[R2GpsSearch::Capacity];int count=0,n=goalNode;
    while(n>=0 && count<total) {path[count++]=n;n=search.parent[n];}
    if(!count || path[count-1]!=startNode) return;
    pointCount=0;Push(source);
    for(int i=count-1;i>=0 && pointCount<510;i--) {
        n=path[i];
        if(n>=ns && n<ns+nc) {
            const DRIVER2_CURVE& c=Driver2CurvesPtr[n-ns];VECTOR a,b;Ends(n,a,b);
            VECTOR prev=points[pointCount-1];
            bool forward=D2(prev.vx,prev.vz,a.vx,a.vz)<=D2(prev.vx,prev.vz,b.vx,b.vz);
            int span=(c.end-c.start)&4095;
            int from=forward ? 0:span,to=forward ? span:0;
            if(i==count-1) {int t=(ratan2(source.vx-c.Midx,source.vz-c.Midz)-c.start)&4095;if(t<=span) from=t;}
            if(i==0) {int t=(ratan2(destination.vx-c.Midx,destination.vz-c.Midz)-c.start)&4095;if(t<=span) to=t;}
            int steps=((from>to ? from-to:to-from)+127)/128;if(steps<1) steps=1;
            for(int k=0;k<=steps;k++) Push(CurvePoint(n-ns,c.start+from+(to-from)*k/steps));
        } else if(i!=count-1 && i!=0) Push(Point(nodes[n].x,nodes[n].z));
    }
    // A very long route is retained only near the player; never join a
    // truncated polyline to a distant destination with an invented shortcut.
    if(pointCount<510) Push(destination);
    if(reportedTarget!=targetId) {
        R2_3DS_Trace("GPS: route ready target=%d roads=%d points=%d",targetId,count,pointCount);
        reportedTarget=targetId;
    }
}
static int Destination(VECTOR& p) {
    if(!Mission.active || !MissionTargets || GameType==GAME_TAKEADRIVE) return -1;
    for(int i=0;i<MAX_MISSION_TARGETS;i++) {
        MS_TARGET* t=&MissionTargets[i];
        if(TargetComplete(t,-1) || !TargetActive(t,0) || !(t->s.target_flags&TARGET_FLAG_VISIBLE_ALLP) || !(t->s.display_flags&0x50)) continue;
        if(t->type==Target_Point) {p=Point(t->s.point.posX,t->s.point.posZ);return i;}
        if(t->type==Target_Car) {
            int slot=t->s.car.slot;
            if(slot>=0 && slot<MAX_CARS) p=Point(car_data[slot].hd.where.t[0],car_data[slot].hd.where.t[2]);
            else p=Point(t->s.car.posX,t->s.car.posZ);
            return i;
        }
        if(t->type==Target_Event && t->s.event.eventPos) {
            VECTOR* event=*(VECTOR**)&t->s.event.eventPos;if(event) {p=*event;return i;}
        }
    }
    return -1;
}
void R2GpsReset() {mission=-1;city=-1;pointCount=0;phase=0;targetId=-1;build=0;reportedTarget=-1;}
static void Update() {
    clockFrame++;
    if(mission!=gCurrentMissionNumber || city!=GameLevel) {
        R2GpsReset();mission=gCurrentMissionNumber;city=GameLevel;
        ns=NumDriver2Straights;nc=NumDriver2Curves;nj=NumDriver2Junctions;total=ns+nc+nj;
        nextUpdate=0;
    }
    if(total<=0 || total>R2GpsSearch::Capacity || ns<0 || nc<0 || nj<0) return;
    if(build<total) {for(int budget=128;budget-- && build<total;build++) BuildNode(build);return;}
    VECTOR goal;int id=Destination(goal);
    if(id<0) {pointCount=0;phase=0;targetId=-1;return;}
    if(id!=targetId) {targetId=id;pointCount=0;phase=0;nextUpdate=0;}
    if(!phase && clockFrame>=nextUpdate) {
        source=Point(MainPlayer.pos[0],MainPlayer.pos[2]);destination=goal;
        scan=0;startNode=Dense(RoadInCell(&source));goalNode=-1;fallbackStart=-1;
        nearestStart=nearestGoal=INT64_MAX;phase=1;
    }
    if(phase==1) {
        for(int budget=256;budget-- && scan<ns+nc;scan++) {
            int64_t d=RoadDistance(scan,destination);if(d<nearestGoal) {nearestGoal=d;goalNode=scan;}
            if(startNode<0) {d=RoadDistance(scan,source);if(d<nearestStart) {nearestStart=d;fallbackStart=scan;}}
        }
        if(scan==ns+nc) {
            // RoadInCell covers loaded regions; an off-road player uses the
            // closest road, with this bounded fallback scan only when needed.
            if(startNode<0) startNode=fallbackStart;
            search.Begin(nodes,total,startNode,goalNode);phase=2;
        }
    }
    if(phase==2 && search.Step(128)!=0) {
        if(search.status==1) FinishPath();else {pointCount=0;if(reportedTarget!=targetId) {R2_3DS_Trace("GPS: destination disconnected");reportedTarget=targetId;}}
        phase=0;nextUpdate=clockFrame+60;
    }
}
static int Out(int x,int y,int l,int t,int r,int b) {return (x<l ? 1:0)|(x>r ? 2:0)|(y<t ? 4:0)|(y>b ? 8:0);}
static bool Clip(int& x0,int& y0,int& x1,int& y1) {
    int l=gMapXOffset+1,r=gMapXOffset+MAP_SIZE_W-1,t=gMapYOffset+1,b=gMapYOffset+MAP_SIZE_H-1;
    for(int it=0;it<8;it++) {
        int a=Out(x0,y0,l,t,r,b),c=Out(x1,y1,l,t,r,b);if(!(a|c)) return true;if(a&c) return false;
        int o=a ? a:c,x,y;
        if(o&12) {y=(o&4)?t:b;x=x0+(int)((int64_t)(x1-x0)*(y-y0)/(y1-y0));}
        else {x=(o&1)?l:r;y=y0+(int)((int64_t)(y1-y0)*(x-x0)/(x1-x0));}
        if(a){x0=x;y0=y;}else{x1=x;y1=y;}
    }return false;
}
void R2GpsDraw() {
    Update();if(pointCount<2) return;
    int drawn=0;
    for(int i=1;i<pointCount && drawn<64;i++) {
        VECTOR p[2]={points[i-1],points[i]},q[2];WorldToOverheadMapPositions(p,q,2,0,0);
        int x0=q[0].vx,y0=q[0].vz,x1=q[1].vx,y1=q[1].vz;
        if(!Clip(x0,y0,x1,y1)) continue;
        LINE_F2* line=(LINE_F2*)current->primptr;setLineF2(line);setRGB0(line,32,220,255);
        setXY2(line,x0,y0,x1,y1);addPrim(current->ot,line);current->primptr+=sizeof(LINE_F2);drawn++;
    }
}
