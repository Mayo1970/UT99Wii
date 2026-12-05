// Gekko has no fsqrt, so newlib's software sqrt cost about 11% of the main thread in a botmatch.
// These replace libm's sqrt/sqrtf for the whole link: frsqrte estimate plus Newton steps.
#include <math.h>

static inline double WiiRsqrtEstimate( double X )
{
	double Y;
	__asm__( "frsqrte %0,%1" : "=f"(Y) : "f"(X) );
	return Y;
}

// The 1/4096 estimate doubles its correct bits per step: 2 steps give 48 bits before the correction.
static inline double WiiSqrt( double X, int Steps )
{
	if( !(X>0.0) )
		return X==0.0 ? X : __builtin_nan("");
	if( X==__builtin_inf() )
		return X;
	double Y = WiiRsqrtEstimate( X );
	double HalfX = 0.5*X;
	for( int i=0; i<Steps; i++ )
		Y = Y*(1.5-HalfX*Y*Y);
	// One Heron correction with a fused residual removes the last ulps of the product.
	double R = X*Y;
	return R + (X-R*R)*(0.5*Y);
}

extern "C" double sqrt( double X )
{
	return WiiSqrt( X, 2 );
}

extern "C" float sqrtf( float X )
{
	return (float)WiiSqrt( X, 2 );
}

#ifdef WII_PROFILE
#include <stdio.h>
#include <string.h>

extern "C" double __ieee754_sqrt( double );
extern "C" float __ieee754_sqrtf( float );

// Compares with newlib's exact sqrt over a log-spread range; prints the worst error in ulps.
void appWiiSqrtSelfTest()
{
	unsigned DoubleOff=0, FloatOff=0;
	long long DoubleWorst=0, FloatWorst=0;
	double X = 1e-30;
	for( int i=0; i<200000; i++, X*=1.000691 )
	{
		double A=sqrt(X), B=__ieee754_sqrt(X);
		long long IA, IB;
		memcpy( &IA, &A, 8 );
		memcpy( &IB, &B, 8 );
		long long D = IA>IB ? IA-IB : IB-IA;
		if( D ) DoubleOff++;
		if( D>DoubleWorst ) DoubleWorst=D;
		float F=(float)X, FA=sqrtf(F), FB=__ieee754_sqrtf(F);
		int JA, JB;
		memcpy( &JA, &FA, 4 );
		memcpy( &JB, &FB, 4 );
		int E = JA>JB ? JA-JB : JB-JA;
		if( E ) FloatOff++;
		if( E>FloatWorst ) FloatWorst=E;
	}
	printf( "PROFSQRT samples=200000 double_off=%u double_worst_ulp=%lld float_off=%u float_worst_ulp=%lld\n",
		DoubleOff, DoubleWorst, FloatOff, FloatWorst );
}
#endif
