

/* this ALWAYS GENERATED file contains the definitions for the interfaces */


 /* File created by MIDL compiler version 8.01.0628 */
/* at Tue Jan 19 11:14:07 2038
 */
/* Compiler settings for E:/Folders/Documents/Dev/Full Projects/Orbi/software/src/bridge/controller.idl:
    Oicf, W1, Zp8, env=Win64 (32b run), target_arch=AMD64 8.01.0628 
    protocol : dce , ms_ext, app_config, c_ext, robust
    error checks: allocation ref bounds_check enum stub_data 
    VC __declspec() decoration level: 
         __declspec(uuid()), __declspec(selectany), __declspec(novtable)
         DECLSPEC_UUID(), MIDL_INTERFACE()
*/
/* @@MIDL_FILE_HEADING(  ) */

#pragma warning( disable: 4049 )  /* more than 64k source lines */


/* verify that the <rpcndr.h> version is high enough to compile this file*/
#ifndef __REQUIRED_RPCNDR_H_VERSION__
#define __REQUIRED_RPCNDR_H_VERSION__ 475
#endif

#include "rpc.h"
#include "rpcndr.h"

#ifndef __RPCNDR_H_VERSION__
#error this stub requires an updated version of <rpcndr.h>
#endif /* __RPCNDR_H_VERSION__ */


#ifndef __controller_h__
#define __controller_h__

#if defined(_MSC_VER) && (_MSC_VER >= 1020)
#pragma once
#endif

#ifndef DECLSPEC_XFGVIRT
#if defined(_CONTROL_FLOW_GUARD_XFG)
#define DECLSPEC_XFGVIRT(base, func) __declspec(xfg_virtual(base, func))
#else
#define DECLSPEC_XFGVIRT(base, func)
#endif
#endif

/* Forward Declarations */ 

#ifdef __cplusplus
extern "C"{
#endif 


#ifndef __Controller_INTERFACE_DEFINED__
#define __Controller_INTERFACE_DEFINED__

/* interface Controller */
/* [ref][implicit_handle][version][uuid] */ 

void Op0( 
    /* [out] */ long *a,
    /* [out] */ long *b,
    /* [out] */ long *c,
    /* [out] */ long *d);

void Op1( 
    /* [out] */ long *a);

void Op2( 
    /* [in] */ long a,
    /* [in] */ long b);

void ReadAxes( 
    /* [out] */ short axes[ 6 ]);

void Op4( 
    /* [in] */ long a,
    /* [in] */ long b,
    /* [in] */ long c,
    /* [out] */ long *d);


extern handle_t controllerBinding;


extern RPC_IF_HANDLE Controller_v1_0_c_ifspec;
extern RPC_IF_HANDLE Controller_v1_0_s_ifspec;
#endif /* __Controller_INTERFACE_DEFINED__ */

/* Additional Prototypes for ALL interfaces */

/* end of Additional Prototypes */

#ifdef __cplusplus
}
#endif

#endif


