// ngrescue.mdl: frees the phone's internal memory (C:) from the memory card
// at boot, for a phone that shows a white screen because C: is full.
//
// apparc loads every recognizer in ?:\system\recogs\ on every drive when the
// phone starts, the memory card's too, and a recognizer needs no space on
// C:. This one recognises nothing. When it is created it checks C:'s free
// space; below KTrigger it moves the largest files from C: to the card,
// under E:\ngrescue\C\ with their paths kept, until KWantFree is free. Files
// in C:\System\Data\ (the phone's own settings) stay. Every move is listed
// in E:\ngrescue\log.txt, so the files can be put back with a file manager
// or ngage-link. With KTrigger or more free it moves nothing, so the card
// can stay in the phone; it still logs that it was loaded and how much was
// free, so a missing log means the phone never loaded it.
#include <apmrec.h>
#include <apmstd.h>
#include <e32base.h>
#include <e32std.h>
#include <e32svr.h>
#include <f32file.h>

const TInt KTrigger = 128 * 1024;  // act below this much free on C:
const TInt KWantFree = 512 * 1024; // and free this much
const TInt KMaxFiles = 256;

_LIT(KLogDir, "E:\\ngrescue\\");
_LIT(KLogFile, "E:\\ngrescue\\log.txt");
_LIT(KBackup, "E:\\ngrescue\\C\\");
_LIT(KKeep, "C:\\SYSTEM\\DATA\\");

class CRescueRecognizer : public CApaDataRecognizerType
{
  public:
    CRescueRecognizer() : CApaDataRecognizerType(TUid::Uid(0x0E4E5051), CApaDataRecognizerType::ELow)
    {
        iCountDataTypes = 0;
    }
    TUint PreferredBufSize() { return 0; }
    TDataType SupportedDataTypeL(TInt /*aIndex*/) const { return TDataType(); }

  private:
    void DoRecognizeL(const TDesC & /*aName*/, const TDesC8 & /*aBuffer*/) { iConfidence = ENotRecognized; }
};

struct TCand
{
    TInt iSize;
    TFileName iName;
};

class TRescue
{
  public:
    TRescue() : iCount(0), iLogOpen(EFalse) {}
    void Run();

  private:
    TInt FreeC();
    void Log(TRefByValue<const TDesC> aFmt, ...);
    void Scan(const TDesC &aDir, TInt aDepth);
    void Add(const TDesC &aName, TInt aSize);
    TInt Move(const TDesC &aName);

    RFs iFs;
    RFile iLog;
    TInt iCount;
    TBool iLogOpen;
    TCand iCand[KMaxFiles];
};

TInt TRescue::FreeC()
{
    TVolumeInfo vi;
    if (iFs.Volume(vi, EDriveC) != KErrNone) {
        return -1;
    }
    return (TInt)vi.iFree.Low();
}

void TRescue::Log(TRefByValue<const TDesC> aFmt, ...)
{
    VA_LIST list;
    VA_START(list, aFmt);
    TBuf<320> line;
    line.FormatList(aFmt, list);
    RDebug::Print(_L("ngrescue: %S"), &line);
    if (!iLogOpen) {
        iFs.MkDirAll(KLogDir);
        if (iLog.Open(iFs, KLogFile, EFileWrite | EFileShareAny) != KErrNone &&
            iLog.Create(iFs, KLogFile, EFileWrite | EFileShareAny) != KErrNone) {
            return;
        }
        TInt end = 0;
        iLog.Seek(ESeekEnd, end);
        iLogOpen = ETrue;
    }
    TBuf8<322> l8;
    l8.Copy(line);
    l8.Append(_L8("\r\n"));
    iLog.Write(l8);
    iLog.Flush();
}

// Keeps the KMaxFiles largest files, the list sorted largest first.
void TRescue::Add(const TDesC &aName, TInt aSize)
{
    TInt i = iCount;
    if (i == KMaxFiles) {
        if (aSize <= iCand[KMaxFiles - 1].iSize) {
            return;
        }
        i--;
    } else {
        iCount++;
    }
    while (i > 0 && iCand[i - 1].iSize < aSize) {
        iCand[i] = iCand[i - 1];
        i--;
    }
    iCand[i].iSize = aSize;
    iCand[i].iName = aName;
}

void TRescue::Scan(const TDesC &aDir, TInt aDepth)
{
    TFileName upper(aDir);
    upper.UpperCase();
    if (upper.Compare(KKeep) == 0 || aDepth > 8) {
        return;
    }
    CDir *list = NULL;
    TFileName wild(aDir);
    wild.Append(_L("*"));
    if (iFs.GetDir(wild, KEntryAttNormal | KEntryAttDir | KEntryAttHidden | KEntryAttSystem, ESortNone,
                   list) != KErrNone) {
        return;
    }
    for (TInt i = 0; i < list->Count(); i++) {
        const TEntry &e = (*list)[i];
        TFileName path(aDir);
        if (path.Length() + e.iName.Length() + 1 > path.MaxLength()) {
            continue;
        }
        path.Append(e.iName);
        if (e.IsDir()) {
            path.Append(_L("\\"));
            Scan(path, aDepth + 1);
        } else if (!e.IsReadOnly()) {
            Add(path, e.iSize);
        }
    }
    delete list;
}

// Copies the file to the card, checks the copy's size, then deletes it
// from C:.
TInt TRescue::Move(const TDesC &aName)
{
    TFileName dest(KBackup);
    dest.Append(aName.Mid(3));
    TParsePtrC parse(dest);
    iFs.MkDirAll(parse.DriveAndPath());
    RFile in, out;
    TInt r = in.Open(iFs, aName, EFileRead | EFileShareReadersOnly);
    if (r != KErrNone) {
        return r;
    }
    r = out.Replace(iFs, dest, EFileWrite);
    if (r != KErrNone) {
        in.Close();
        return r;
    }
    TBuf8<4096> buf;
    TInt total = 0;
    for (;;) {
        r = in.Read(buf);
        if (r != KErrNone || buf.Length() == 0) {
            break;
        }
        r = out.Write(buf);
        if (r != KErrNone) {
            break;
        }
        total += buf.Length();
    }
    TInt inSize = -1;
    in.Size(inSize);
    in.Close();
    if (r == KErrNone) {
        r = out.Flush();
    }
    out.Close();
    if (r == KErrNone && total != inSize) {
        r = KErrCorrupt;
    }
    if (r != KErrNone) {
        iFs.Delete(dest);
        return r;
    }
    return iFs.Delete(aName);
}

void TRescue::Run()
{
    if (iFs.Connect() != KErrNone) {
        return;
    }
    TInt before = FreeC();
    if (before < 0 || before >= KTrigger) {
        Log(_L("loaded, C: has %d bytes free, nothing to do"), before);
        if (iLogOpen) {
            iLog.Close();
        }
        iFs.Close();
        return;
    }
    Log(_L("loaded, C: has %d bytes free, moving files to the card"), before);
    Scan(_L("C:\\"), 0);
    TInt moved = 0;
    for (TInt i = 0; i < iCount && FreeC() < KWantFree; i++) {
        TInt r = Move(iCand[i].iName);
        Log(_L("%S (%d bytes): %d"), &iCand[i].iName, iCand[i].iSize, r);
        if (r == KErrNone) {
            moved++;
        }
    }
    Log(_L("moved %d files, C: has %d bytes free"), moved, FreeC());
    if (iLogOpen) {
        iLog.Close();
    }
    iFs.Close();
}

static TInt RescueThread(TAny * /*aPtr*/)
{
    CTrapCleanup *cleanup = CTrapCleanup::New();
    // TRescue holds the file list, too big for a stack.
    TRescue *rescue = new TRescue;
    if (rescue) {
        rescue->Run();
        delete rescue;
    }
    delete cleanup;
    return KErrNone;
}

EXPORT_C CApaDataRecognizerType *CreateRecognizer()
{
    // apparc's own stack is too small for the directory scan, so the work
    // runs in a thread of its own; apparc waits for it, so C: has room
    // again before the rest of the phone starts.
    RThread thread;
    if (thread.Create(_L("NGRescue"), RescueThread, 0x10000, 0x1000, 0x80000, NULL) == KErrNone) {
        TRequestStatus status;
        thread.Logon(status);
        thread.Resume();
        User::WaitForRequest(status);
        thread.Close();
    }
    return new CRescueRecognizer;
}

GLDEF_C TInt E32Dll(TDllReason /*aReason*/)
{
    return KErrNone;
}
