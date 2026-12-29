#pragma once
#include <stdint.h>

struct R2GpsNode { int x,z,links[4]; };

// Incremental Dijkstra: bounded work, indexed heap (no duplicate heap entries).
class R2GpsSearch {
public:
    enum { Capacity=8192 };
    const R2GpsNode* nodes;
    int count,goal,heapSize,status; // 0 searching, 1 found, -1 unreachable/invalid
    uint32_t distance[Capacity];
    int16_t parent[Capacity],heap[Capacity],position[Capacity];
    void Begin(const R2GpsNode* graph,int n,int from,int to) {
        nodes=graph;count=n;goal=to;heapSize=0;status=-1;
        if (!graph || n<=0 || n>Capacity || from<0 || from>=n || to<0 || to>=n) return;
        for (int i=0;i<n;i++) {distance[i]=0x3fffffff;parent[i]=-1;position[i]=-1;}
        distance[from]=0;heap[0]=from;position[from]=0;heapSize=1;status=0;
    }
    static uint32_t Cost(const R2GpsNode& a,const R2GpsNode& b) {
        int64_t x=(int64_t)a.x-b.x,z=(int64_t)a.z-b.z;
        uint64_t cost=(x<0 ? -x:x)+(z<0 ? -z:z)+1;
        return cost<0x1fffffff ? (uint32_t)cost : 0x1fffffff;
    }
    int Step(int budget) {
        while (status==0 && budget-->0) {
            if (!heapSize) {status=-1;break;}
            int u=heap[0];position[u]=-2;
            if (--heapSize) {
                heap[0]=heap[heapSize];position[heap[0]]=0;
                int p=0;
                for (;;) {
                    int c=p*2+1;if(c>=heapSize) break;
                    if(c+1<heapSize && distance[heap[c+1]]<distance[heap[c]]) c++;
                    if(distance[heap[p]]<=distance[heap[c]]) break;
                    Swap(p,c);p=c;
                }
            }
            if(u==goal) {status=1;break;}
            for(int e=0;e<4;e++) {
                int v=nodes[u].links[e];
                if(v<0 || v>=count || position[v]==-2) continue;
                uint32_t candidate=distance[u]+Cost(nodes[u],nodes[v]);
                if(candidate>=distance[v]) continue;
                distance[v]=candidate;parent[v]=u;
                int p=position[v];
                if(p<0) {p=heapSize++;heap[p]=v;position[v]=p;}
                while(p && distance[heap[p]]<distance[heap[(p-1)/2]]) {
                    int q=(p-1)/2;Swap(p,q);p=q;
                }
            }
        }
        return status;
    }
private:
    void Swap(int a,int b) {
        int t=heap[a];heap[a]=heap[b];heap[b]=t;
        position[heap[a]]=a;position[heap[b]]=b;
    }
};
