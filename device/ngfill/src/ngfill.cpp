// ngfill.exe: fills the phone's internal memory (C:) with files, to model
// the white screen a real N-Gage shows when C: is full.
//
// It writes C:\ngfill\fillNNNN.bin in 64 KB steps, then smaller ones, until
// the file server answers KErrDiskFull, and reports C:'s free space before
// and after with RDebug::Print ("ngfill: ...") and in E:\ngfill\log.txt.
// If E:\ngfill\leave.txt holds a decimal number, it stops that many bytes
// short of full instead. Deleting C:\ngfill frees the space again.
#include <e32base.h>
#include <e32std.h>
#include <e32svr.h>
#include <f32file.h>

_LIT(KLogDir, "E:\\ngfill\\");
_LIT(KLogFile, "E:\\ngfill\\log.txt");
_LIT(KLeaveFile, "E:\\ngfill\\leave.txt");
_LIT(KFillDir, "C:\\ngfill\\");

static RFs gFs;
static RFile gLog;
static TBool gHaveLog;

static void Log(TRefByValue<const TDesC> aFmt, ...)
{
    VA_LIST list;
    VA_START(list, aFmt);
    TBuf<160> line;
    line.FormatList(aFmt, list);
    RDebug::Print(_L("ngfill: %S"), &line);
    if (gHaveLog) {
        TBuf8<162> l8;
        l8.Copy(line);
        l8.Append(_L8("\r\n"));
        gLog.Write(l8);
        gLog.Flush();
    }
}

static TInt FreeC()
{
    TVolumeInfo vi;
    TInt r = gFs.Volume(vi, EDriveC);
    if (r != KErrNone) {
        Log(_L("Volume(C:) failed %d"), r);
        return -1;
    }
    // C: is a few MB, so the low word is the whole value.
    return (TInt)vi.iFree.Low();
}

static TInt ReadLeave()
{
    RFile f;
    if (f.Open(gFs, KLeaveFile, EFileRead | EFileShareAny) != KErrNone) {
        return 0;
    }
    TBuf8<16> b;
    f.Read(b);
    f.Close();
    TLex8 lex(b);
    TInt v = 0;
    lex.Val(v);
    return v < 0 ? 0 : v;
}

static TInt Fill(TInt aLeave)
{
    HBufC8 *buf = HBufC8::New(65536);
    if (!buf) {
        return KErrNoMemory;
    }
    TPtr8 p = buf->Des();
    p.Fill(0x5A, 65536);
    gFs.MkDirAll(KFillDir);
    TInt files = 0;
    TInt step = 65536;
    TInt r = KErrNone;
    // One file per 256 KB, so the directory stays small.
    while (step >= 16) {
        TBuf<40> name;
        name.Format(_L("C:\\ngfill\\fill%04d.bin"), files);
        RFile f;
        r = f.Replace(gFs, name, EFileWrite);
        if (r != KErrNone) {
            Log(_L("create %S: %d"), &name, r);
            break;
        }
        files++;
        TInt written = 0;
        while (written < 262144) {
            TInt freeNow = FreeC();
            TInt want = step;
            if (aLeave > 0 && freeNow >= 0 && freeNow - want < aLeave) {
                want = freeNow - aLeave;
                if (want <= 0) {
                    break;
                }
            }
            r = f.Write(p.Left(want));
            if (r == KErrNone) {
                r = f.Flush();
            }
            if (r != KErrNone) {
                break;
            }
            written += want;
        }
        f.Close();
        if (r == KErrDiskFull) {
            step /= 4;
            continue;
        }
        if (r != KErrNone) {
            Log(_L("write: %d"), r);
            break;
        }
        if (aLeave > 0 && FreeC() <= aLeave) {
            break;
        }
    }
    delete buf;
    Log(_L("files %d, last result %d"), files, r);
    return KErrNone;
}

GLDEF_C TInt E32Main()
{
    if (gFs.Connect() != KErrNone) {
        return 1;
    }
    gFs.MkDirAll(KLogDir);
    gHaveLog = gLog.Replace(gFs, KLogFile, EFileWrite | EFileShareAny) == KErrNone;
    TInt leave = ReadLeave();
    TInt before = FreeC();
    Log(_L("C: free before %d bytes, leaving %d"), before, leave);
    Fill(leave);
    TInt after = FreeC();
    Log(_L("C: free after %d bytes"), after);
    if (gHaveLog) {
        gLog.Close();
    }
    gFs.Close();
    return 0;
}
