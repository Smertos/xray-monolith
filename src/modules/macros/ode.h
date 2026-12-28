#pragma once
// Macros that a module cannot export. Generated from the headers that define them.
#define dCROSS144(a,op,b,c) dCROSSpqr(a,op,b,c,1,4,4)
#define dCROSSpqr(a,op,b,c,p,q,r) (a)[ 0] op ((b)[ q]*(c)[2*r] - (b)[2*q]*(c)[ r]); (a)[ p] op ((b)[2*q]*(c)[ 0] - (b)[ 0]*(c)[2*r]); (a)[2*p] op ((b)[ 0]*(c)[ r] - (b)[ q]*(c)[ 0]);
#define NUMC_MASK (0xffff)
#define dRecip(x) ((float)(1.0f/(x)))
#define dCROSS114(a,op,b,c) dCROSSpqr(a,op,b,c,1,1,4)
#define REAL(x) (x ## f)
#define dSqrt(x) ((float)_sqrt(x))
#define dCROSS(a,op,b,c) (a)[0] op ((b)[1]*(c)[2] - (b)[2]*(c)[1]); (a)[1] op ((b)[2]*(c)[0] - (b)[0]*(c)[2]); (a)[2] op ((b)[0]*(c)[1] - (b)[1]*(c)[0]);
#define dQtoR(q,R) dRfromQ((R),(q))
#define dRecipSqrt(x) ((float)(1.0f/_sqrt(x)))
#define dFabs(x) ((float)_abs(x))
#define dInfinity _INFINITY4
#define _INFINITY4 HUGE_VALF
