#include "Psx.h"
// Multiplayer lockstep: tiap frame kirim input lokal (2 byte), tunggu input remote.
// Wi-Fi: TCP lewat RSocket (RConnection ke WLAN IAP). Bluetooth: RFCOMM (kerangka, perlu SDP + dialog pilih perangkat).
CNetplay* CNetplay::NewL() { return new (ELeave) CNetplay; }
CNetplay::CNetplay() : iMode(ENetOff) {}
CNetplay::~CNetplay() { Stop(); }

TInt CNetplay::Start(TNetMode aMode, const TDesC& aAddr, TInt aPort)
    {
    Stop();
    TInt err = iServ.Connect(); if (err) return err;
    if (aMode == ENetWifiHost || aMode == ENetWifiJoin)
        {
        if (aMode == ENetWifiHost)
            {
            err = iListen.Open(iServ, KAfInet, KSockStream, KProtocolInetTcp);
            if (!err) { TInetAddr a(KInetAddrAny, aPort); err = iListen.Bind(a); }
            if (!err) err = iListen.Listen(1);
            if (!err) { err = iSock.Open(iServ); TRequestStatus st; iListen.Accept(iSock, st); User::WaitForRequest(st); err = st.Int(); } // TODO: async
            }
        else
            {
            err = iSock.Open(iServ, KAfInet, KSockStream, KProtocolInetTcp);
            TInetAddr a; if (!err) err = a.Input(aAddr);
            a.SetPort(aPort);
            if (!err) { TRequestStatus st; iSock.Connect(a, st); User::WaitForRequest(st); err = st.Int(); } // TODO: async + timeout
            }
        }
    else
        {
        // Bluetooth: gunakan KBTAddrFamily / KL2CAPProtocol atau RFCOMM (KRFCOMM), daftarkan service lewat RSdp,
        // pilih perangkat dengan RNotifier (KDeviceSelectionNotifierUid). TODO.
        err = KErrNotSupported;
        }
    iConnected = (err == KErrNone); iMode = iConnected ? aMode : ENetOff;
    TLog::Write(iConnected ? _L8("Netplay terhubung") : _L8("Netplay gagal"));
    return err;
    }

void CNetplay::Stop() { if (iMode != ENetOff) { iSock.Close(); iListen.Close(); iServ.Close(); } iMode = ENetOff; iConnected = EFalse; }

TInt CNetplay::Exchange(TUint16 aLocal, TUint16& aRemote, TInt aTimeoutMs)
    {
    if (!iConnected) return KErrNotReady;
    TBuf8<2> out; out.Append(aLocal & 0xFF); out.Append(aLocal >> 8);
    TRequestStatus ws; iSock.Write(out, ws); User::WaitForRequest(ws); if (ws != KErrNone) return ws.Int();
    TBuf8<2> in; TRequestStatus rs, ts; RTimer tm; tm.CreateLocal();
    iSock.Read(in, rs); tm.After(ts, aTimeoutMs * 1000);
    User::WaitForRequest(rs, ts);
    if (rs == KRequestPending) { iSock.CancelRead(); User::WaitForRequest(rs); tm.Close(); return KErrTimedOut; }
    tm.Cancel(); User::WaitForRequest(ts); tm.Close();
    if (rs != KErrNone || in.Length() < 2) return KErrGeneral;
    aRemote = (TUint16)(in[0] | (in[1] << 8));
    return KErrNone;
    }
