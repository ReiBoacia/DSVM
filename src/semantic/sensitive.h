#pragma once
#include <shlwapi.h>
/* Never parse credential stores, secrets, encryption keys or browser login
   records. No pattern is supplied to the models. A skipped object can keep
   its permitted location and suffix metadata only. */
static inline bool sem_sensitive_path(const DsvmFile *f)
{
    static const wchar_t *exts[]={L"key",L"pfx",L"p12",L"pem",L"kdbx",L"kdb",L"jks",L"ppk",L"gpg",L"age",
        L"ovpn",L"p7b",L"p7c",L"p7m",L"p7s",L"p8",L"pkcs8",L"pkcs12",L"enc",L"cer",L"crt",L"der",
        L"jceks",L"keystore",L"kdbx4",L"bks",L"keychain",L"keytab",L"rdp",L"pgp",L"xrm-ms",L"pwl"};
    if(!f||!f->path||!f->name||!f->extension||(f->attributes&FILE_ATTRIBUTE_ENCRYPTED))return true;
    for(size_t j=0;j<SEM_CAP(exts);j++)if(eq(f->extension,exts[j]))return true;
    if(eq(f->name,L"Login Data")||eq(f->name,L"Web Data")||eq(f->name,L"Cookies")||
       eq(f->name,L"Local State")||eq(f->name,L"History")||eq(f->name,L"NTUSER.DAT")||
       eq(f->name,L"shadow")||eq(f->name,L"passwd")||!_wcsnicmp(f->name,L".env",4))return true;
    static const wchar_t *redacted[]={L"password",L"credential",L"private_key",L"private-key",L"\\wallet",
        L"\\secrets\\",L"\\.ssh\\",L"\\.gnupg\\",L"\\.aws\\",L"\\.azure\\",L"\\.kube\\",L"\\Microsoft\\Protect\\",
        L"\\Microsoft\\Vault\\",L"\\Microsoft\\Crypto\\",L"\\System32\\config\\",L"\\authtoken",L"\\tokens\\",
        L"\\session storage\\",L"\\login data",L"\\profiles\\keys\\",L"\\auth.json",L"\\id_rsa",L"\\id_ed25519",
        L"\\user secrets\\",L"\\id_dsa",L"\\id_ecdsa",L"\\key4.db",L"\\logins.json",L"\\.netrc",
        L"\\.npmrc",L"\\refresh_token",L"\\oauth_token",L"\\service-account",L"\\api_key",L"\\api-key",L"\\access_token",L"\\keychain",L"密钥",L"口令",L"凭据",L"密码"};
    for(size_t j=0;j<SEM_CAP(redacted);j++)if(StrStrIW(f->path,redacted[j]))return true;
    return false;
}
