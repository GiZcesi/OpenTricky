"""List<T>.Sort(Comparison<T>) as .NET (Core 3+/5+) does it: introsort, NOT stable. Needed so that hash tables
with equal hashes come out in the same order as SSX-Library's."""
def sort(a,key):
    a=list(a); cmp=lambda x,y:(key(x)>key(y))-(key(x)<key(y))
    def swap_if_greater(lo,i,j):
        if cmp(a[lo+i],a[lo+j])>0: a[lo+i],a[lo+j]=a[lo+j],a[lo+i]
    def insertion(lo,n):
        for i in range(n-1):
            t=a[lo+i+1]; j=i
            while j>=0 and cmp(t,a[lo+j])<0: a[lo+j+1]=a[lo+j]; j-=1
            a[lo+j+1]=t
    def down(lo,i,n):
        d=a[lo+i-1]
        while i<=n>>1:
            c=2*i
            if c<n and cmp(a[lo+c-1],a[lo+c])<0: c+=1
            if not cmp(d,a[lo+c-1])<0: break
            a[lo+i-1]=a[lo+c-1]; i=c
        a[lo+i-1]=d
    def heap(lo,n):
        for i in range(n>>1,0,-1): down(lo,i,n)
        for i in range(n,1,-1):
            a[lo],a[lo+i-1]=a[lo+i-1],a[lo]; down(lo,1,i-1)
    def partition(lo,n):
        hi=n-1; mid=hi>>1
        swap_if_greater(lo,0,mid); swap_if_greater(lo,0,hi); swap_if_greater(lo,mid,hi)
        piv=a[lo+mid]; a[lo+mid],a[lo+hi-1]=a[lo+hi-1],a[lo+mid]
        l,r=0,hi-1
        while l<r:
            l+=1
            while cmp(a[lo+l],piv)<0: l+=1
            r-=1
            while cmp(piv,a[lo+r])<0: r-=1
            if l>=r: break
            a[lo+l],a[lo+r]=a[lo+r],a[lo+l]
        if l!=hi-1: a[lo+l],a[lo+hi-1]=a[lo+hi-1],a[lo+l]
        return l
    def intro(lo,n,depth):
        while n>1:
            if n<=16:
                if n==2: swap_if_greater(lo,0,1); return
                if n==3: swap_if_greater(lo,0,1); swap_if_greater(lo,0,2); swap_if_greater(lo,1,2); return
                insertion(lo,n); return
            if depth==0: heap(lo,n); return
            depth-=1
            p=partition(lo,n)
            intro(lo+p+1,n-(p+1),depth)
            n=p
    if len(a)>1: intro(0,len(a),2*((len(a)).bit_length()-1+1))
    return a
