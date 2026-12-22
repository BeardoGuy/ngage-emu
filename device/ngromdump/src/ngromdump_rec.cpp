// ngromdump.mdl: starts E:\ngromdump\ngromdump.exe once at boot, from the
// memory card, so that nothing is installed on the phone. apparc loads
// every recognizer in ?:\system\recogs\ when the phone starts. This one
// recognises nothing; it only starts the dump in a process of its own and
// returns at once. When E:\ngromdump\done.txt (written at the end) or
// started.txt (written first) exists it starts nothing: the card can stay
// in the phone, and a dump that a restart cut short does not start again
// by itself (delete started.txt to retry).
#include <apmrec.h>
#include <apmstd.h>
#include <e32base.h>
#include <e32std.h>
#include <f32file.h>

_LIT(KExe, "E:\\ngromdump\\ngromdump.exe");
_LIT(KDone, "E:\\ngromdump\\done.txt");
_LIT(KStarted, "E:\\ngromdump\\started.txt");

class CDumpRecognizer : public CApaDataRecognizerType
{
  public:
    CDumpRecognizer() : CApaDataRecognizerType(TUid::Uid(0x0E4E5053), CApaDataRecognizerType::ELow)
    {
        iCountDataTypes = 0;
    }
    TUint PreferredBufSize() { return 0; }
    TDataType SupportedDataTypeL(TInt /*aIndex*/) const { return TDataType(); }

  private:
    void DoRecognizeL(const TDesC & /*aName*/, const TDesC8 & /*aBuffer*/) { iConfidence = ENotRecognized; }
};

EXPORT_C CApaDataRecognizerType *CreateRecognizer()
{
    RFs fs;
    if (fs.Connect() == KErrNone) {
        TEntry e;
        if (fs.Entry(KDone, e) != KErrNone && fs.Entry(KStarted, e) != KErrNone && fs.Entry(KExe, e) == KErrNone) {
            RProcess p;
            if (p.Create(KExe, KNullDesC) == KErrNone) {
                p.Resume();
                p.Close();
            }
        }
        fs.Close();
    }
    return new CDumpRecognizer;
}

GLDEF_C TInt E32Dll(TDllReason /*aReason*/)
{
    return KErrNone;
}
