/* Read-only Windows 8+ Spell Checking API. No user dictionary registration,
 * Add, Ignore or AutoCorrect calls. */
#define EC_SPELL_INTERNAL
#include "app/spell_dict.h"

#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <spellcheck.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* spellcheck.h declares these identifiers but the SDK's uuid.lib does not
 * always define them for C callers. Keep the two values local to this file. */
static const CLSID ec_factory_class = {
    0x7ab36653, 0x1796, 0x484b, {0xbd, 0xfa, 0xe7, 0x4f, 0x1d, 0xb7, 0xc1, 0xdc}
};
static const IID ec_factory_iid = {
    0x8e018a9d, 0x2415, 0x4677, {0xbf, 0x08, 0x79, 0x4e, 0xa6, 0x1f, 0x94, 0xbb}
};

struct ec_spell_native {
    ISpellChecker *checker[2];
    bool uninitialize;
};

void ec_spell_native_free(ec_spell_native *native) {
    if (!native) return;
    for (int i = 0; i < 2; i++) {
        if (native->checker[i]) ISpellChecker_Release(native->checker[i]);
    }
    if (native->uninitialize) CoUninitialize();
    free(native);
}

ec_spell_native *ec_spell_native_open(const ec_spell_options *options, char *error, size_t cap) {
    ec_spell_native *native = calloc(1, sizeof *native);
    if (!native) {
        if (error && cap) snprintf(error, cap, "Out of memory.");
        return NULL;
    }
    ISpellCheckerFactory *factory = NULL;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    /* S_FALSE also owes a CoUninitialize. An existing MTA belongs to the host. */
    native->uninitialize = SUCCEEDED(hr);
    if (native->uninitialize || hr == RPC_E_CHANGED_MODE) {
        hr = CoCreateInstance(&ec_factory_class, NULL, CLSCTX_INPROC_SERVER, &ec_factory_iid, (void **)&factory);
    }
    if (FAILED(hr) || !factory) {
        if (error && cap) snprintf(error, cap, "Windows spell checker unavailable (0x%08lX).", (unsigned long)hr);
        ec_spell_native_free(native);
        return NULL;
    }
    const char *first = options->language[0][0] ? options->language[0] : "en-US";
    for (int i = 0; i < 2; i++) {
        const char *tag = i ? options->language[1] : first;
        if (!*tag || (i && !_stricmp(tag, first))) continue;
        WCHAR language[512];
        BOOL supported = FALSE;
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, tag, -1, language, 512) ||
            FAILED(ISpellCheckerFactory_IsSupported(factory, language, &supported)) || !supported ||
            FAILED(ISpellCheckerFactory_CreateSpellChecker(factory, language, &native->checker[i])) ||
            !native->checker[i]) {
            if (error && cap) snprintf(error, cap, "Windows spelling language %d unavailable: %s", i + 1, tag);
            ISpellCheckerFactory_Release(factory);
            ec_spell_native_free(native);
            return NULL;
        }
    }
    ISpellCheckerFactory_Release(factory);
    return native;
}

bool ec_spell_native_has(ec_spell_native *native, const char *word) {
    WCHAR wide[128];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, word, -1, wide, 128)) return false;
    for (int i = 0; i < 2; i++) {
        ISpellChecker *checker = native->checker[i];
        IEnumSpellingError *errors = NULL;
        if (!checker || FAILED(ISpellChecker_Check(checker, wide, &errors)) || !errors) continue;
        ISpellingError *issue = NULL;
        HRESULT hr = IEnumSpellingError_Next(errors, &issue);
        if (issue) ISpellingError_Release(issue);
        IEnumSpellingError_Release(errors);
        if (hr == S_FALSE) return true;  /* no errors in this language */
    }
    return false;
}

int ec_spell_native_suggest(ec_spell_native *native, const char *word, char out[8][128]) {
    WCHAR wide[128];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, word, -1, wide, 128)) return 0;
    IEnumString *lists[2] = {NULL, NULL};
    for (int i = 0; i < 2; i++) {
        ISpellChecker *checker = native->checker[i];
        if (checker && FAILED(ISpellChecker_Suggest(checker, wide, &lists[i]))) lists[i] = NULL;
    }
    /* Interleave provider rankings so the first language cannot crowd out the
     * second. Bound enumeration even if a provider repeats the same result. */
    int count = 0;
    for (int round = 0; round < 16 && (lists[0] || lists[1]); round++) {
        for (int i = 0; i < 2 && count < 8; i++) {
            if (!lists[i]) continue;
            LPOLESTR value = NULL;
            ULONG fetched = 0;
            HRESULT hr = IEnumString_Next(lists[i], 1, &value, &fetched);
            if (hr != S_OK || !value) {
                CoTaskMemFree(value);
                IEnumString_Release(lists[i]);
                lists[i] = NULL;
                continue;
            }
            char text[128];
            int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, text, 128, NULL, NULL);
            CoTaskMemFree(value);
            if (size <= 1 || !strcmp(text, word)) continue;
            int j = 0;
            while (j < count && _stricmp(out[j], text)) j++;
            if (j == count) memcpy(out[count++], text, (size_t)size);
        }
        if (count == 8) break;
    }
    for (int i = 0; i < 2; i++) if (lists[i]) IEnumString_Release(lists[i]);
    return count;
}
