#include "../gps_path.h"
#include <cassert>
#include <cstdio>
static R2GpsSearch search;
int main() {
    R2GpsNode graph[6]={
        {0,0,{1,2,-1,999}}, {100,0,{4,-1,-1,-1}},
        {0,1,{3,0,-1,-1}}, {1,1,{4,-1,-1,-1}},
        {2,0,{-1,-1,-1,-1}}, {500,500,{-1,-1,-1,-1}}
    };
    search.Begin(graph,6,0,4);
    assert(search.Step(0)==0 && search.heapSize==1);
    assert(search.Step(1)==0);
    int calls=0;while(search.Step(1)==0) assert(++calls<6);
    assert(search.status==1 && search.distance[4]==7);
    assert(search.parent[4]==3 && search.parent[3]==2 && search.parent[2]==0);
    search.Begin(graph,6,0,5);assert(search.Step(20)==-1);
    search.Begin(graph,6,4,0);assert(search.Step(20)==-1); // directed connections
    search.Begin(graph,6,2,2);assert(search.Step(1)==1 && search.distance[2]==0);
    search.Begin(graph,6,-1,2);assert(search.status==-1);
    search.Begin(graph,R2GpsSearch::Capacity+1,0,2);assert(search.status==-1);
    std::puts("GPS: shortest route, cycles, invalid links, disconnected/directed graph and step budget OK");
}
