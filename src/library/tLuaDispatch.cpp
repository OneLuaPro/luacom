/**
 tLuaDispatch.cpp: tLuaDispatch class.
 This is an IDispatch implementation that wraps a Lua object.
 
 original author: Vinicius Almendra
*/

#include "tLuaDispatch.h"
#include "tLuaCOM.h"
#include "tLuaCOMException.h"
#include "tCOMUtil.h"
#include "LuaAux.h"
#include "tUtil.h"
#include "LuaCompat.h"

namespace
{
// Implementation-table metamethods run under Lua protection. Translate their
// failures to C++ exceptions so Invoke restores its stack and COM callers unwind.
int protectedMemberSet(lua_State* L)
{
  lua_settable(L, 1);
  return 0;
}

void callMemberAccess(lua_State* L, int arguments, int results)
{
  tStringBuffer error;
  if(luaCompat_call(L, arguments, results, error) != 0)
    COM_EXCEPTION(error.getBuffer() ? error.getBuffer() : "Lua member access failed");
}

// Match lua_gettable(L, -2), including preserving the table beneath its result.
void getMember(lua_State* L)
{
  const int table = lua_gettop(L) - 1;
  if(!lua_checkstack(L, 3))
    COM_EXCEPTION("Insufficient Lua stack space for member lookup");
  lua_pushcfunction(L, LuaAux::getTableValue);
  lua_pushvalue(L, table);
  lua_pushvalue(L, table + 1);
  callMemberAccess(L, 2, 1);
  lua_replace(L, -2);
}

// Match lua_settable(L, -3), consuming the key and value but retaining the table.
void setMember(lua_State* L)
{
  const int table = lua_gettop(L) - 2;
  if(!lua_checkstack(L, 4))
    COM_EXCEPTION("Insufficient Lua stack space for member assignment");
  lua_pushcfunction(L, protectedMemberSet);
  lua_pushvalue(L, table);
  lua_pushvalue(L, table + 1);
  lua_pushvalue(L, table + 2);
  callMemberAccess(L, 3, 0);
  lua_pop(L, 2);
}
}

// hacks for certain compilers
#if defined(__MINGW32__) || defined(__CYGWIN__)
#define GUIDKIND_DEFAULT_SOURCE_DISP_IID 1
#endif

volatile long tLuaDispatch::NEXT_ID = 0;

tLuaDispatch::ProvideClassInfo2::ProvideClassInfo2(ITypeInfo* p_coclassinfo,
                                                   IUnknown* p_pUnk)
{
  coclassinfo = p_coclassinfo;
  coclassinfo->AddRef();
  pUnk = p_pUnk;
}

tLuaDispatch::ProvideClassInfo2::~ProvideClassInfo2()
{
  coclassinfo->Release();
}

STDMETHODIMP tLuaDispatch::ProvideClassInfo2::QueryInterface(
                                                            REFIID riid,
                                                            void ** ppvObj)
{
  return pUnk->QueryInterface(riid, ppvObj);
}

STDMETHODIMP_(ULONG) tLuaDispatch::ProvideClassInfo2::AddRef(void)
{
  return pUnk->AddRef();
}

STDMETHODIMP_(ULONG) tLuaDispatch::ProvideClassInfo2::Release(void)
{
  return pUnk->Release();
}


STDMETHODIMP tLuaDispatch::ProvideClassInfo2::GetClassInfo(ITypeInfo** ppTypeInfo)
{
  if(!ppTypeInfo)
    return E_POINTER;

  *ppTypeInfo = coclassinfo;
  coclassinfo->AddRef();

  return S_OK;
}

STDMETHODIMP tLuaDispatch::ProvideClassInfo2::GetGUID(DWORD dwGuidKind,
                                                     GUID * pGUID)
{
  ITypeInfo* source_typeinfo = NULL;
  TYPEATTR *typeattr = NULL;
  HRESULT hr = S_OK;

  if(!pGUID)
    return E_POINTER;

  if(dwGuidKind == GUIDKIND_DEFAULT_SOURCE_DISP_IID)
  {
    source_typeinfo = 
      tCOMUtil::GetDefaultInterfaceTypeInfo(coclassinfo, true);

    if(!source_typeinfo)
      return E_UNEXPECTED;

    hr = source_typeinfo->GetTypeAttr(&typeattr);

    if(FAILED(hr) || !typeattr)
    {
      if(typeattr)
        source_typeinfo->ReleaseTypeAttr(typeattr);
      source_typeinfo->Release();
      return E_UNEXPECTED;
    }

   *pGUID = typeattr->guid;

   source_typeinfo->ReleaseTypeAttr(typeattr);
   source_typeinfo->Release();
  }
  else
    return E_INVALIDARG;

  return S_OK;
}



///
/// IUnknown Methods
///


STDMETHODIMP
tLuaDispatch::QueryInterface(REFIID riid, void FAR* FAR* ppv)
{
    if(!ppv)
      return E_POINTER;

    if(IsEqualIID(riid, IID_IUnknown)  ||
       IsEqualIID(riid, IID_IDispatch) ||
       IsEqualIID(riid, interface_iid)) {
      *ppv = (IDispatch*)this;
      AddRef();
      return NOERROR;       
    }

    if((IsEqualIID(riid, IID_IProvideClassInfo) ||
        IsEqualIID(riid, IID_IProvideClassInfo2)   )  &&
       classinfo2)
    {
      *ppv = classinfo2;
      classinfo2->AddRef();
      return NOERROR;
    }

    if(IsEqualIID(riid, IID_IConnectionPointContainer) &&
      cpc)
    {
      *ppv = cpc;
      cpc->AddRef();
      return NOERROR;
    }

    if(IsEqualIID(riid, IID_ILuaDispatch))
    {
      *ppv = (ILuaDispatch*)this;
      AddRef();
      return NOERROR;
    }

    *ppv = NULL;
    return ResultFromScode(E_NOINTERFACE);
}


STDMETHODIMP_(ULONG)
tLuaDispatch::AddRef()
{
    return ++m_refs;
}


STDMETHODIMP_(ULONG)
tLuaDispatch::Release()
{
  assert(m_refs > 0);
  if(--m_refs == 0)
  {
    // unlock Lua table.
    luaL_unref(L, LUA_REGISTRYINDEX, table_ref);

    // free libs

    while(num_methods--)
    {
      typeinfo->ReleaseFuncDesc(funcinfo[num_methods].funcdesc);
      delete[] funcinfo[num_methods].name;
    }

    delete[] funcinfo;
    typeinfo->Release();
    typeinfo = NULL;

    delete typehandler;

    if(cpc)
      delete cpc;

    if(classinfo2)
      delete classinfo2;

    // destroi objeto
    delete this;
    return 0;
  }

  return m_refs;
}


///
///  IDispatch Methods
///



STDMETHODIMP
tLuaDispatch::GetTypeInfoCount(unsigned int FAR* pctinfo)
{
    if(!pctinfo)
      return E_POINTER;

    *pctinfo = 1;
    return NOERROR;
}


STDMETHODIMP
tLuaDispatch::GetTypeInfo(unsigned int itinfo, LCID lcid, ITypeInfo FAR* FAR* pptinfo)
{
  if(itinfo != 0)
    return ResultFromScode(TYPE_E_ELEMENTNOTFOUND);

  if(pptinfo == NULL)
    return ResultFromScode(E_POINTER);

  typeinfo->AddRef();
  *pptinfo = typeinfo;

  return NOERROR;
}


STDMETHODIMP
tLuaDispatch::GetIDsOfNames(
    REFIID riid,
    OLECHAR FAR* FAR* rgszNames,
    unsigned int cNames,
    LCID lcid,
    DISPID FAR* rgdispid)
{
    // this object only exposes a "default" interface.
    if(!IsEqualIID(riid, IID_NULL))
      return ResultFromScode(DISP_E_UNKNOWNINTERFACE);

    return DispGetIDsOfNames(typeinfo, rgszNames, cNames, rgdispid);
}

STDMETHODIMP
tLuaDispatch::Invoke(
    DISPID dispidMember,
    REFIID riid,
    LCID lcid,
    unsigned short wFlags,
    DISPPARAMS FAR* pdispparams,
    VARIANT FAR* pvarResult,
    EXCEPINFO FAR* pexcepinfo,
    unsigned int FAR* puArgErr)
{
  HRESULT hresult         = 0;
  const stkIndex baseidx = lua_gettop(L); // stack index on entry

  if(wFlags & ~(DISPATCH_METHOD | DISPATCH_PROPERTYGET | DISPATCH_PROPERTYPUT |
      DISPATCH_PROPERTYPUTREF))
    return ResultFromScode(E_INVALIDARG);

  if(!IsEqualIID(riid, IID_NULL))
    return ResultFromScode(DISP_E_UNKNOWNINTERFACE);

  // lookup method dispatch ID.
  int index = 0;
  for(index = 0; index < num_methods; index++)
  {
    if(funcinfo[index].funcdesc->memid == dispidMember &&
       funcinfo[index].funcdesc->invkind & wFlags)
       break;
  }

  if(index >= num_methods)
  {
    tUtil::log_verbose("tLuaDispatch", "DISPID 0x%.8x not found.",
      dispidMember);
    return (ResultFromScode(DISP_E_MEMBERNOTFOUND));
  }

  // one stack slot for each argument, and some for the calls below
  if(!lua_checkstack(L, static_cast<int>(pdispparams->cArgs) + LUA_MINSTACK))
    return E_OUTOFMEMORY;

  // gets a reference to the implementation table
  lua_rawgeti(L, LUA_REGISTRYINDEX, table_ref);
  int implementation_table = lua_gettop(L);

  HRESULT retval = NOERROR;
  try
  {
    switch(wFlags)
    {
    case DISPATCH_METHOD:
      retval = method(
        funcinfo[index].name,
        funcinfo[index].funcdesc,
        lcid,
        pdispparams,
        pvarResult,
        pexcepinfo,
        puArgErr);
      break;

    case DISPATCH_METHOD | DISPATCH_PROPERTYGET:
      // sometimes the caller can't tell the difference between
      // a property get and a method call. We try first a
      // method call and then, if the member is not a function,
      // try a property get. A property can also be a function
      // that ignores the index and returns a table.
      // A function that has failed must not run again.

      {
        retval = method(
          funcinfo[index].name,
          funcinfo[index].funcdesc,
          lcid,
          pdispparams,
          pvarResult,
          pexcepinfo,
          puArgErr);

        if(retval == DISP_E_MEMBERNOTFOUND ||
           (retval == DISP_E_BADPARAMCOUNT &&
            funcinfo[index].funcdesc->invkind == INVOKE_PROPERTYGET))
        {
          lua_settop(L, implementation_table); // reset before next call
          retval = propertyget(
            funcinfo[index].name,
            funcinfo[index].funcdesc,
            pdispparams,
            pvarResult,
            pexcepinfo,
            puArgErr);
        }
      }
      break;

    case DISPATCH_PROPERTYGET:
      retval = propertyget(
        funcinfo[index].name,
        funcinfo[index].funcdesc,
        pdispparams,
        pvarResult,
        pexcepinfo,puArgErr);
      break;

    case DISPATCH_PROPERTYPUT:
      retval = propertyput(
        funcinfo[index].name,
        pdispparams,
        pvarResult,
        pexcepinfo,puArgErr);
      break;

    case DISPATCH_PROPERTYPUTREF:
        retval = DISP_E_EXCEPTION;
        FillExceptionInfo(pexcepinfo, "Property putref not supported.");
      break;

    default: // we can't arrive here unless for a bug...
      retval =  DISP_E_MEMBERNOTFOUND;
      break;
    }
  }
  catch(class tLuaCOMException& e)
  {
    retval = DISP_E_EXCEPTION;
    FillExceptionInfo(pexcepinfo, e.getMessage());
  }

  if(retval == DISP_E_MEMBERNOTFOUND)
  {
    tUtil::log_verbose("tLuaDispatch", "Member '%s' not found (0x%.8x)",
      funcinfo[index].name, dispidMember);
  }
  else
  {
    tUtil::log_verbose("tLuaDispatch", "Member '%s' called (0x%.8x)",
      funcinfo[index].name, dispidMember);
  }

  lua_settop(L, baseidx); // reset on exit
  return retval;
}

STDMETHODIMP tLuaDispatch::PushIfSameState(lua_State *p_L) {
  lua_rawgeti(p_L, LUA_REGISTRYINDEX, table_ref);
  if(lua_isnil(p_L, -1)) {
    lua_pop(p_L,1);
    return E_FAIL;
  }
  const void *p1 = lua_topointer(p_L, -1);
  lua_rawgeti(L, LUA_REGISTRYINDEX, table_ref);
  const void *p2 = lua_topointer(L, -1);
  if(p1 == p2) {
    lua_pop(L, 1);
    return S_OK;
  } else {
    lua_pop(L, 1);
    lua_pop(p_L, 1);
    return E_FAIL;
  }
}

tLuaDispatch::tLuaDispatch(lua_State* p_L, ITypeInfo * pTypeinfo, int ref)
{
  HRESULT hr;
  TYPEATTR * ptypeattr = NULL;
  FUNCDESC * funcdesc = NULL;

  // Calls can arrive long after the coroutine of the creator has ended.
  L = luaCompat_mainThread(p_L);

  // gets a locked reference to the implementation object
  lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
  int locked_ref = luaL_ref(L, LUA_REGISTRYINDEX);
  table_ref = locked_ref;

  m_refs = 0;

  typeinfo = pTypeinfo;

  typeinfo->AddRef();

  typehandler = NULL;
  funcinfo = NULL;
  num_methods = 0;
  cpc = NULL;
  classinfo2 = NULL;

  try
  {
    // initialize type converter
    typehandler = new tLuaCOMTypeHandler(typeinfo);

    hr = typeinfo->GetTypeAttr(&ptypeattr);

    CHECK(SUCCEEDED(hr) && ptypeattr != NULL, INTERNAL_ERROR);

    memcpy(&interface_iid, &ptypeattr->guid, sizeof(IID));


    // Obtain all the descriptions of the functions and store them in a table.

    unsigned int n = ptypeattr->cFuncs;
    typeinfo->ReleaseTypeAttr(ptypeattr);
    ptypeattr = NULL;

    funcinfo = new tFuncInfo[n];

    for (unsigned int i = 0; i < n;i++)
    {
      hr = typeinfo->GetFuncDesc(i, &funcdesc);

      CHECK(SUCCEEDED(hr) && funcdesc != NULL, INTERNAL_ERROR);

      // ignores functions not accessible via Automation
      if(funcdesc->wFuncFlags & FUNCFLAG_FRESTRICTED)
      {
        typeinfo->ReleaseFuncDesc(funcdesc);
        funcdesc = NULL;
        continue;
      }

      BSTR names[1] = { NULL };
      unsigned int found = 0;
      hr = typeinfo->GetNames(funcdesc->memid, names, 1, &found);
      if(FAILED(hr) || found != 1 || names[0] == NULL)
      {
        if(names[0])
          SysFreeString(names[0]);
        typeinfo->ReleaseFuncDesc(funcdesc);
        funcdesc = NULL;
        LUACOM_EXCEPTION(INTERNAL_ERROR);
      }

      const int str_size = WideCharToMultiByte(CP_ACP, 0, names[0], -1,
                                                NULL, 0, NULL, NULL);
      if(str_size == 0)
      {
        SysFreeString(names[0]);
        typeinfo->ReleaseFuncDesc(funcdesc);
        funcdesc = NULL;
        LUACOM_EXCEPTION(WINDOWS_ERROR);
      }

      char * method_name = NULL;
      try
      {
        method_name = new char[str_size];
      }
      catch (...)
      {
        SysFreeString(names[0]);
        typeinfo->ReleaseFuncDesc(funcdesc);
        funcdesc = NULL;
        throw;
      }

      if(WideCharToMultiByte(CP_ACP, 0, names[0], -1, method_name,
                             str_size, NULL, NULL) != str_size)
      {
        delete[] method_name;
        SysFreeString(names[0]);
        typeinfo->ReleaseFuncDesc(funcdesc);
        funcdesc = NULL;
        LUACOM_EXCEPTION(WINDOWS_ERROR);
      }
      SysFreeString(names[0]);

      funcinfo[num_methods].funcdesc = funcdesc;
      funcinfo[num_methods].name = method_name;
      funcdesc = NULL;

      num_methods++;
    }
  }
  catch (...)
  {
    if(funcdesc)
      typeinfo->ReleaseFuncDesc(funcdesc);
    if(ptypeattr)
      typeinfo->ReleaseTypeAttr(ptypeattr);
    while(num_methods--)
    {
      typeinfo->ReleaseFuncDesc(funcinfo[num_methods].funcdesc);
      delete[] funcinfo[num_methods].name;
    }
    delete[] funcinfo;
    delete typehandler;
    typeinfo->Release();
    typeinfo = NULL;
    luaL_unref(L, LUA_REGISTRYINDEX, table_ref);
    throw;
  }

  ID = InterlockedIncrement(&(tLuaDispatch::NEXT_ID));
  tUtil::log_verbose("tLuaDispatch", "%.4d:created", ID);

  return;
}


tLuaDispatch * tLuaDispatch::CreateLuaDispatch(lua_State* L,
                                               ITypeInfo* interface_typeinfo,
                                               int ref
                                               )
{
  tLuaDispatch *pdisp = 
    new tLuaDispatch(L, interface_typeinfo, ref);

  lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
  lua_pushlightuserdata(L, idxDispatch);
  lua_pushlightuserdata(L, pdisp);
  lua_rawset(L,-3);
  lua_pop(L, 1);

  pdisp->AddRef();

  return pdisp;
}

/*
 Fills an EXCEPINFO structure.
*/
void tLuaDispatch::FillExceptionInfo(EXCEPINFO *pexcepinfo, const char *text)
{
  CHECKPARAM(text);

  tUtil::log("tLuaDispatch", "Exception (%s)", text);

  if(!pexcepinfo)
    return;

  BSTR source = NULL;
  BSTR description = NULL;
  try
  {
    source = tUtil::string2bstr("LuaCOM");
    description = tUtil::string2bstr(text);
  }
  catch(class tLuaCOMException& e)
  {
    SysFreeString(source);
    pexcepinfo->wCode = 1000;
    pexcepinfo->wReserved = 0;
    pexcepinfo->bstrSource = NULL;
    pexcepinfo->bstrDescription = NULL;
    pexcepinfo->bstrHelpFile = NULL;
    pexcepinfo->pvReserved = NULL;
    pexcepinfo->pfnDeferredFillIn = NULL;
    pexcepinfo->scode =
      e.code == tLuaCOMException::MALLOC_ERROR ? E_OUTOFMEMORY : E_FAIL;
    return;
  }

  pexcepinfo->wCode             = 1000;
  pexcepinfo->wReserved         = 0;
  pexcepinfo->bstrSource        = source;
  pexcepinfo->bstrDescription   = description;
  pexcepinfo->bstrHelpFile      = NULL;
  pexcepinfo->pvReserved        = NULL;
  pexcepinfo->pfnDeferredFillIn = NULL;
  pexcepinfo->scode             = 0;
}


// helper function for Invoke().
// note: does not restore Lua stack
HRESULT tLuaDispatch::propertyget(const char* name,
                                  FUNCDESC* funcdesc,
                                  DISPPARAMS *pdispparams,
                                  VARIANT *pvarResult,
                                  EXCEPINFO *pexcepinfo,
                                  unsigned int *puArgErr)
{
  // the value contained in the table.
  lua_pushstring(L, name);
  getMember(L);
  stkIndex member = lua_gettop(L);

  if(lua_isnil(L, member))
  {
    return DISP_E_MEMBERNOTFOUND;
  }

  // if field holds a function, calls it passing the parameters
  if(lua_isfunction(L, member))
  {
    // first, the self parameter
    lua_pushvalue(L, -2);
    int i = pdispparams->cArgs;

    while(i--)
      typehandler->com2lua(L, pdispparams->rgvarg[i]);

    tStringBuffer err;
    luaCompat_call(L, pdispparams->cArgs + 1, 1, err);

    if(err)
    {
      FillExceptionInfo(pexcepinfo, err);
      return DISP_E_EXCEPTION;
    }
  }

  if(pdispparams->cArgs > 0) // parameterized propertyget
  {
    if(lua_istable(L, member))
    {
      lua_pushvalue(L, member);
      typehandler->com2lua(L, pdispparams->rgvarg[pdispparams->cArgs - 1]);

      getMember(L);
      member = lua_gettop(L);
    }
    else
    {
      // functions as a normal propget, ignoring parameters
    }
  }

  // Converts Lua result to DISPPARAMS.

  if(pvarResult != NULL)
  {
    typehandler->setRetval(L, funcdesc, member, pvarResult);
  }

  return S_OK;
}

// helper function for Invoke().
// note: does not restore Lua stack
HRESULT tLuaDispatch::propertyput(const char* name,
                                  DISPPARAMS *pdispparams,
                                  VARIANT *pvarResult,
                                  EXCEPINFO *pexcepinfo,
                                  unsigned int *puArgErr)
{
  // gets the current of the field
  lua_pushstring(L, name);
  getMember(L);

  // If field to be set holds a function, calls it passing the
  // value to be set
  if(lua_isfunction(L, -1))
  {
    stkIndex function = lua_gettop(L);

    // first, the self param
    lua_pushvalue(L, -2);

    // pushes all the arguments
    int i = pdispparams->cArgs;

    while(i--)
      typehandler->com2lua(L, pdispparams->rgvarg[i]);

    tStringBuffer err;
    luaCompat_call(L, pdispparams->cArgs + 1, 0, err);

    if(err)
    {
      FillExceptionInfo(pexcepinfo, err);
      return DISP_E_EXCEPTION;
    }
  }
  else if(pdispparams->cArgs == 1) // propput normal
  {
    lua_pop(L, 1); // removes value of the field

    lua_pushstring(L, name);

    // value to be set
    typehandler->com2lua(L, pdispparams->rgvarg[pdispparams->cArgs - 1]);

    setMember(L);
  }
  else if(pdispparams->cArgs == 2) // parameterized propertyput
  {
    stkIndex member = lua_gettop(L);

    if(lua_istable(L, member) || lua_isuserdata(L, member)) 
    {
      lua_pushvalue(L, member);

      // index
      typehandler->com2lua(L, pdispparams->rgvarg[pdispparams->cArgs - 1]);

      // value to be set
      typehandler->com2lua(L, pdispparams->rgvarg[pdispparams->cArgs - 2]);

      setMember(L);
    }
    else
    {
      FillExceptionInfo(pexcepinfo, "Parametrized property puts only "
        "implemented for tables and userdata's.");

      return DISP_E_EXCEPTION;
    }
  }
  else
  {
    FillExceptionInfo(pexcepinfo, "Property puts with more than two "
      "parameters aren't supported.");

    return DISP_E_EXCEPTION;
  }

  return S_OK;
}


// Helper function for Invoke().
// note: does not restore Lua stack
HRESULT tLuaDispatch::method(const char* name,
                             FUNCDESC* funcdesc,
                             LCID lcid,
                             DISPPARAMS *pdispparams,
                             VARIANT *pvarResult,
                             EXCEPINFO *pexcepinfo,
                             unsigned int *puArgErr)
{
  // push Lua function (member) from implementation table
  lua_pushstring(L, name);
  getMember(L);
  const stkIndex memberidx = lua_gettop(L);  // and stack index
      
  // test whether it's really a function
  if(!lua_isfunction(L, memberidx))
  {
    return DISP_E_MEMBERNOTFOUND;
  }

  if(!typehandler->acceptsArguments(funcdesc, pdispparams))
    return DISP_E_BADPARAMCOUNT;

  // convert parameters and stacks

  // push self argument
  lua_rawgeti(L, LUA_REGISTRYINDEX, table_ref);
  
  // push COM arguments
  typehandler->pushLuaArgs(
    L,
    pdispparams,
    funcdesc,
    lcid ? lcid : LOCALE_USER_DEFAULT);

  // call Lua function
  tStringBuffer errmsg;
  int result = luaCompat_call(L, lua_gettop(L) - memberidx, LUA_MULTRET, errmsg);
  if(result)
  {
    FillExceptionInfo(pexcepinfo, LuaAux::makeLuaErrorMessage(result, errmsg));
    return DISP_E_EXCEPTION;
  }
  // note: only return values are left above baseidx
  stkIndex returnidx = memberidx; // start index of return values

  // The first value is the return value, also if the caller has no use for
  // it. Event interfaces declare methods without a return value as HRESULT.
  const VARTYPE result_type = funcdesc->elemdescFunc.tdesc.vt;
  const bool has_result = result_type != VT_VOID &&
    (pvarResult != NULL || result_type != VT_HRESULT) &&
    lua_type(L, returnidx) != LUA_TNONE;

  // set COM out arguments
  const stkIndex outidx = has_result ? returnidx + 1 : returnidx;
  if(lua_type(L, outidx) != LUA_TNONE)
    typehandler->setOutValues(L, funcdesc, pdispparams, outidx);

  // set COM return value, last, as the caller ignores it after an error
  if(has_result && pvarResult != NULL)
    typehandler->setRetval(L, funcdesc, returnidx, pvarResult);

  return S_OK;
}

void tLuaDispatch::SetCoClassinfo(ITypeInfo *coclassinfo)
{
  classinfo2 = new ProvideClassInfo2(coclassinfo, (IDispatch*)this);
  CHKMALLOC(classinfo2);
}

void tLuaDispatch::BeConnectable(void)
{
  tCOMPtr<IProvideClassInfo2> class_info;
  CHK_COM_CODE(QueryInterface(IID_IProvideClassInfo2, (void**)&class_info));
  tCOMPtr<ITypeInfo> coclass_info;
  CHK_COM_CODE(class_info->GetClassInfo(&coclass_info));
  CHK_LCOM_ERR(coclass_info, "Coclass type information is unavailable.");

  TYPEATTR* attributes = NULL;
  CHK_COM_CODE(coclass_info->GetTypeAttr(&attributes));
  CHK_LCOM_ERR(attributes, "Coclass attributes are unavailable.");
  const UINT interface_count = attributes->cImplTypes;
  coclass_info->ReleaseTypeAttr(attributes);

  // A class without a selectable source interface has no connection point.
  bool has_source = false;
  for(UINT i = 0; i < interface_count; i++)
  {
    int flags = 0;
    CHK_COM_CODE(coclass_info->GetImplTypeFlags(i, &flags));
    if(((flags & IMPLTYPEFLAG_FDEFAULT) || interface_count == 1) &&
       (flags & IMPLTYPEFLAG_FSOURCE))
    {
      has_source = true;
      break;
    }
  }
  if(!has_source)
    return;

  cpc = new tLuaCOMConnPointContainer(L, (IDispatch*)this);
}

tLuaCOMConnPointContainer* tLuaDispatch::GetConnPointContainer()
{
  return cpc;
}

tLuaDispatch::~tLuaDispatch()
{
  tUtil::log_verbose("tLuaDispatch", "%.4d:destroyed", ID);
}
