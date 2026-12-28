# SPDX-License-Identifier: Apache-2.0
"""Infinity-norm condition numbers of the matrices of the tests of
kernels/algebra/direct, computed exactly with Python fractions (standard
library only), independently of the code under test. The tests derive
their tolerance from the largest value printed (direct_solve_test.cc,
sparse_direct_test.cc). No build or test command runs this script.
"""
from fractions import Fraction as F
def inv(m):
    n=len(m); a=[[F(x) for x in r]+[F(int(i==j)) for j in range(n)] for i,r in enumerate(m)]
    for c in range(n):
        p=max(range(c,n),key=lambda r:abs(a[r][c])); a[c],a[p]=a[p],a[c]
        pv=a[c][c]; a[c]=[x/pv for x in a[c]]
        for r in range(n):
            if r!=c and a[r][c]!=0:
                f=a[r][c]; a[r]=[x-f*y for x,y in zip(a[r],a[c])]
    return [r[n:] for r in a]
def norm(m): return max(sum(abs(F(x)) for x in r) for r in m)
def cond(m): return float(norm(m)*norm(inv(m)))
cases={}
cases['diag']=[[2,0,0,0],[0,-4,0,0],[0,0,8,0],[0,0,0,16]]
cases['lower']=[[2,0,0,0],[1,3,0,0],[-1,2,4,0],[3,-2,1,5]]
cases['upper-bidiag']=[[2 if i==j else (-1 if j==i+1 else 0) for j in range(6)] for i in range(6)]
cases['tridiag']=[[4 if i==j else (-1 if j==i-1 else (2 if j==i+1 else 0)) for j in range(8)] for i in range(8)]
n=10
cases['band21']=[[1 if i==j else 2 if j==i+1 else 3 if j==i-1 else -5 if j==i-2 else 0 for j in range(n)] for i in range(n)]
dg=[0,1,0,2,0,3]
cases['tri-pivot']=[[dg[i] if i==j else 1 if j==i+1 else ((2 if i%2 else -1) if j==i-1 else 0) for j in range(6)] for i in range(6)]
cases['spd-min']=[[min(i,j)+1 for j in range(5)] for i in range(5)]
cases['indef']=[[1 if i==j else 2 for j in range(4)] for i in range(4)]
cases['zero-diag']=[[0,1,2,3],[1,0,4,5],[2,4,0,6],[3,5,6,0]]
cases['nonsym']=[[1,2,0,3],[2,-1,4,0],[0,5,-2,1],[3,0,1,-4]]
def grid(k,d,e):
    n=k*k; a=[[0]*n for _ in range(n)]
    for r in range(k):
        for c in range(k):
            i=r*k+c; a[i][i]=d
            if c>0: a[i][i-1]=-1
            if c+1<k: a[i][i+1]=e
            if r>0: a[i][i-k]=-1
            if r+1<k: a[i][i+k]=e
    return a
cases['grid6-spd']=grid(6,4,-1)
cases['grid6-nonsym']=grid(6,5,-2)
def arrow(n,b):
    a=[[0]*n for _ in range(n)]
    for i in range(n):
        a[i][i]=2*n if i==0 else 4
        if i>0: a[0][i]=1; a[i][0]=b
    return a
cases['arrow10-sym']=arrow(10,1)
cases['arrow10-nonsym']=arrow(10,2)
cases['sparse-indef']=[[1,2,0,0],[2,1,0,0],[0,0,3,1],[0,0,1,3]]
cases['positive-diag']=[[2,0,0,0],[0,4,0,0],[0,0,8,0],[0,0,0,16]]
tall=[[1,0,0],[0,1,0],[0,0,1],[1,1,0],[0,1,1],[1,0,1]]
wide=[[1,2,0,1,0,3],[0,1,1,0,2,1],[1,0,2,1,1,0]]
# Least squares and least norm: the Gram matrices A^T A and A A^T, whose
# condition number is the square of that of A in the 2-norm.
cases['tall-gram']=[[sum(tall[k][i]*tall[k][j] for k in range(6)) for j in range(3)] for i in range(3)]
cases['wide-gram']=[[sum(wide[i][k]*wide[j][k] for k in range(6)) for j in range(3)] for i in range(3)]
cases['grid3-spd']=grid(3,4,-1)
cases['grid3-nonsym']=grid(3,5,-2)
cases['grid4-nonsym']=grid(4,5,-2)
cases['sparse-diag']=[[2,0,0],[0,-4,0],[0,0,8]]
cases['sparse-lower']=[[2,0,0],[1,3,0],[-1,0,4]]
cases['sparse-upper']=[[2,1,0],[0,3,-1],[0,0,4]]
cases['sparse-zero-diag']=[[0,1,0],[1,0,2],[0,2,3]]
cases['pivot-2x2']=[[1,1],[2,1]]
cases['pivot-tiny']=[[1,1,0],[1000,1,1],[0,1,1000]]
cases['pivot-zero-diag']=[[0,1],[1,1]]
cases['lu-2x2']=[[2,0],[1,3]]
cases['cholesky-2x2']=[[2,0],[0,3]]
for k,v in cases.items(): print(f"{k:16s} {cond(v):10.2f}")
print(f"{'largest':16s} {max(cond(v) for v in cases.values()):10.2f}")
