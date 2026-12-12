#include "Online/Backends/SplatPcServer/FriendsClient.hpp"

#include "Online/Backends/SplatPcServer/Identity.hpp"
#include "Utils.hpp"

#include "algorithm"
#include "chrono"
#include "cstdio"
#include "cstring"
#include "thread"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace FriendsDetail {

constexpr uint8_t KindLogin = 1;
constexpr uint8_t KindLoginOk = 2;
constexpr uint8_t KindPresence = 10;
constexpr uint8_t KindPresenceOk = 11;
constexpr uint8_t KindLookup = 12;
constexpr uint8_t KindLookupOk = 13;
constexpr uint8_t KindRequest = 14;
constexpr uint8_t KindRequestOk = 15;
constexpr uint8_t KindAnswer = 16;
constexpr uint8_t KindCancel = 17;
constexpr uint8_t KindOk = 18;
constexpr uint8_t KindError = 99;

bool ValidPseudo(const std::string& Text) {
    if (2 > Text.size() || Text.size() > 10) return false;
    for (size_t I = 0; Text.size() > I; ++I) {
        const char C = Text[I];
        const bool Digit = C >= '0' && '9' >= C;
        const bool Upper = C >= 'A' && 'Z' >= C;
        const bool Lower = C >= 'a' && 'z' >= C;
        if (!Digit && !Upper && !Lower && C != ' ' && C != '_' && C != '.' && C != '-') return false;
    }
    return true;
}

void AppendU32LE(std::string& Out, uint32_t Value) {
    Out += char(Value & 0xFFu);
    Out += char((Value / 256u) & 0xFFu);
    Out += char((Value / 65536u) & 0xFFu);
    Out += char((Value / 16777216u) & 0xFFu);
}

struct Reader {
    const uint8_t* Data{nullptr};
    size_t Size{0};
    size_t Pos{0};
    bool Ok{true};

    uint8_t U8() {
        if (!Ok || Pos > Size || 1 > Size - Pos) {
            Ok = false;
            return 0;
        }
        return Data[Pos++];
    }
    uint16_t U16() {
        const uint32_t Low = U8();
        const uint32_t High = U8();
        return uint16_t(Low + High * 256u);
    }
    uint32_t U32() {
        const uint32_t B0 = U8();
        const uint32_t B1 = U8();
        const uint32_t B2 = U8();
        const uint32_t B3 = U8();
        return B0 + B1 * 256u + B2 * 65536u + B3 * 16777216u;
    }
    std::string Take(size_t Count) {
        if (!Ok || Pos > Size || Count > Size - Pos) {
            Ok = false;
            return std::string();
        }
        std::string Out;
        for (size_t I = 0; Count > I; ++I) Out += char(Data[Pos + I]);
        Pos += Count;
        return Out;
    }
    std::string LenPrefixed() {
        const uint8_t Len = U8();
        return Take(Len);
    }
};

std::string ErrorText(const std::string& Payload) {
    if (3 > Payload.size()) return std::string();
    size_t Len = uint8_t(Payload[2]);
    if (Len > Payload.size() - 3) Len = Payload.size() - 3;
    return Payload.substr(3, Len);
}

bool WriteAtomicFile(const std::filesystem::path& Path, const std::string& Content) {
    std::string Err;
    std::filesystem::path Tmp = Path;
    Tmp += ".tmp";
    if (!Utils::WriteTextFile(Tmp.string(), Content, &Err)) return false;
    std::error_code Ec;
    std::filesystem::rename(Tmp, Path, Ec);
    if (Ec) return Utils::WriteTextFile(Path.string(), Content, &Err);
    return true;
}

std::string StatusMessage(int Status, const std::string& Payload) {
    if (Status == 401) return "session expired, try again";
    std::string Text = ErrorText(Payload);
    if (!Text.empty()) return Utils::CleanOneLine(Text);
    char Buf[32];
    std::snprintf(Buf, sizeof(Buf), "error %d", Status);
    return Buf;
}

} // namespace FriendsDetail

FriendsClient::FriendsClient() = default;

FriendsClient::~FriendsClient() {
    Stop();
}

void FriendsClient::Start(uint32_t ServerAddrHostValue, uint16_t ServerPortHostValue, uint32_t PidValue,
                          std::string PasswordValue, std::string PseudoValue, std::filesystem::path FriendsDir) {
    Stop();
    ServerAddrHost = ServerAddrHostValue;
    ServerPortHost = ServerPortHostValue;
    Pid = PidValue;
    Password = std::move(PasswordValue);
    Pseudo = std::move(PseudoValue);
    Dir = std::move(FriendsDir);
    Token.clear();
    Message.clear();
    ListCount = 0;
    RequestCount = 0;
    std::error_code Ec;
    std::filesystem::create_directories(Dir, Ec);
    Mutex.lock();
    StopRequested = false;
    Mutex.unlock();
    Worker = std::thread([this]() { Run(); });
    Utils::TraceLog(Utils::LogLevel::Info, "friends", "friends client pid %s friends dir %s", FormatPid(Pid).c_str(),
                    Dir.string().c_str());
}

void FriendsClient::Stop() {
    Mutex.lock();
    StopRequested = true;
    Mutex.unlock();
    if (Worker.joinable()) Worker.join();
}

bool FriendsClient::WaitOrStop() {
    for (int Slice = 0; Slice != 50; ++Slice) {
        Mutex.lock();
        const bool Stop = StopRequested;
        Mutex.unlock();
        if (Stop) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}

bool FriendsClient::EnsureSocket() {
    if (Socket != Net::InvalidHostSocket) return true;
    Net::EnsureSocketLibrary();
    Socket = socket(AF_INET, SOCK_DGRAM, 0);
    if (Socket == Net::InvalidHostSocket) return false;
    Net::IgnoreUdpIcmpErrors(Socket);
    return true;
}

void FriendsClient::CloseSocket() {
    if (Socket != Net::InvalidHostSocket) {
        Net::CloseHostSocket(Socket);
        Socket = Net::InvalidHostSocket;
    }
}

namespace FriendsDetail {
std::string BuildFrame(uint8_t Kind, uint32_t Pid, const std::string& Token, const std::string& Payload) {
    std::string Frame;
    Frame += "SFRD";
    Frame += char(Kind);
    FriendsDetail::AppendU32LE(Frame, Pid);
    if (Kind >= 10) {
        std::string Tok = Token;
        if (Tok.size() > 32) Tok.resize(32);
        while (Tok.size() != 32) Tok += '\0';
        Frame += Tok;
    }
    Frame += Payload;
    return Frame;
}

bool WaitReadable(Net::HostSocket Socket) {
    fd_set Fds;
    FD_ZERO(&Fds);
    FD_SET(Socket, &Fds);
    timeval Tv{};
    Tv.tv_sec = 3;
    Tv.tv_usec = 0;
    return select(int(Socket) + 1, &Fds, nullptr, nullptr, &Tv) > 0;
}

bool ParseReplyHeader(const char* Buffer, int Got, const sockaddr_in& Addr, const sockaddr_in& From, uint32_t Pid,
                      uint8_t& OutKind, size_t& OutHeaderSize) {
    if (From.sin_addr.s_addr != Addr.sin_addr.s_addr || From.sin_port != Addr.sin_port) return false;
    if (9 > Got) return false;
    if (Buffer[0] != 'S' || Buffer[1] != 'F' || Buffer[2] != 'R' || Buffer[3] != 'D') return false;
    OutKind = uint8_t(Buffer[4]);
    uint32_t RespPid = uint8_t(Buffer[5]);
    RespPid += uint32_t(uint8_t(Buffer[6])) * 256u;
    RespPid += uint32_t(uint8_t(Buffer[7])) * 65536u;
    RespPid += uint32_t(uint8_t(Buffer[8])) * 16777216u;
    if (RespPid != Pid) return false;
    OutHeaderSize = OutKind >= 10 ? 41 : 9;
    return true;
}

bool ReceiveReply(Net::HostSocket Socket, const sockaddr_in& Addr, uint32_t Pid, uint8_t& OutKind,
                  std::string& OutPayload, int& OutStatus) {
    if (!FriendsDetail::WaitReadable(Socket)) return false;

    char Buffer[16384];
    sockaddr_in From{};
    socklen_t FromLen = socklen_t(sizeof(From));
    const int Got = recvfrom(Socket, Buffer, int(sizeof(Buffer)), 0, (sockaddr*)&From, &FromLen);
    if (Got == 0 || 0 > Got) return false;
    size_t HeaderSize = 0;
    if (!FriendsDetail::ParseReplyHeader(Buffer, Got, Addr, From, Pid, OutKind, HeaderSize)) return false;
    if (HeaderSize > size_t(Got)) return false;
    OutPayload.assign(Buffer + HeaderSize, size_t(Got) - HeaderSize);
    if (OutKind == FriendsDetail::KindError && OutPayload.size() >= 2)
        OutStatus = int(uint8_t(OutPayload[0])) + int(uint8_t(OutPayload[1])) * 256;
    return true;
}

} // namespace FriendsDetail

bool FriendsClient::Call(uint8_t Kind, const std::string& Payload, uint8_t& OutKind, std::string& OutPayload,
                         int& OutStatus) {
    OutKind = 0;
    OutPayload.clear();
    OutStatus = 0;
    if (!EnsureSocket()) return false;

    sockaddr_in Addr{};
    Addr.sin_family = AF_INET;
    Addr.sin_port = htons(ServerPortHost);
    Addr.sin_addr.s_addr = htonl(ServerAddrHost);

    const std::string Frame = FriendsDetail::BuildFrame(Kind, Pid, Token, Payload);

    const int SentCount = sendto(Socket, Frame.data(), int(Frame.size()), 0, (sockaddr*)&Addr, int(sizeof(Addr)));
    if (SentCount != int(Frame.size())) {
        CloseSocket();
        return false;
    }
    return FriendsDetail::ReceiveReply(Socket, Addr, Pid, OutKind, OutPayload, OutStatus);
}

bool FriendsClient::Login(std::string& Error) {
    Error.clear();
    std::string Pass = Password;
    if (Pass.size() > 16) Pass.resize(16);
    while (Pass.size() != 16) Pass += '0';
    std::string Payload = Pass;
    Payload += Pseudo;
    uint8_t OutKind = 0;
    std::string Out;
    int Status = 0;
    if (!Call(FriendsDetail::KindLogin, Payload, OutKind, Out, Status)) {
        Error = "server unreachable";
        return false;
    }
    if (OutKind != FriendsDetail::KindLoginOk || Out.size() != 32) {
        Error = "sign-in refused";
        return false;
    }
    Token = Out;
    return true;
}

bool FriendsClient::EnsureSession() {
    if (Token.size() == 32) return true;
    std::string Error;
    if (!Login(Error)) {
        Message = Error;
        return false;
    }
    return true;
}

bool FriendsClient::CallAuthed(uint8_t Kind, const std::string& Payload, uint8_t& OutKind, std::string& OutPayload,
                               int& OutStatus) {
    OutKind = 0;
    OutPayload.clear();
    OutStatus = 0;
    if (!EnsureSession()) return false;
    const bool Ok = Call(Kind, Payload, OutKind, OutPayload, OutStatus);
    if (Ok && OutKind == FriendsDetail::KindError && OutStatus == 401) Token.clear();
    return Ok;
}

void FriendsClient::Run() {
    Net::EnsureSocketLibrary();
    while (true) {
        Step();
        if (WaitOrStop()) break;
    }
    CloseSocket();
}

std::string FriendsClient::ReadOwnMode() const {
    auto Text = Utils::ReadTextFile((Dir / (FormatPid(Pid) + ".txt")).string());
    if (!Text.has_value()) return std::string();
    const std::string Body = *Text;
    size_t Start = 0;
    while (Body.size() > Start) {
        size_t End = Body.find('\n', Start);
        if (End == std::string::npos) End = Body.size();
        const std::string Line = Body.substr(Start, End - Start);
        if (Line.rfind("mode=", 0) == 0) {
            const std::string Value = Utils::Trim(Line.substr(5));
            return Utils::IsHexOfLength(Value, 88) ? Value : std::string();
        }
        Start = End + 1;
    }
    return std::string();
}

std::string FriendsClient::TakeCommand(const char* Name) const {
    const std::filesystem::path Path = Dir / Name;
    auto Text = Utils::ReadTextFile(Path.string());
    if (!Text.has_value()) return std::string();
    std::error_code Ec;
    std::filesystem::remove(Path, Ec);
    return Utils::Trim(*Text);
}

void FriendsClient::Answer(const char* Name, const std::string& Code, const std::string& Pseudo,
                           const std::string& Text) const {
    FriendsDetail::WriteAtomicFile(Dir / Name, Code + "|" + Pseudo + "|" + Utils::CleanOneLine(Text) + "\n");
}

int FriendsClient::LookupTarget(const std::string& Pseudo, uint32_t& Target, std::string& Name, uint8_t& Flags,
                                std::string& Error) {
    uint8_t OutKind = 0;
    std::string Out;
    int Status = 0;
    if (!CallAuthed(FriendsDetail::KindLookup, Pseudo, OutKind, Out, Status)) {
        Error = "server unreachable";
        return -1;
    }
    if (OutKind == FriendsDetail::KindError) {
        Error = FriendsDetail::StatusMessage(Status, Out);
        return -1;
    }
    if (OutKind != FriendsDetail::KindLookupOk) {
        Error = "server unreachable";
        return -1;
    }
    FriendsDetail::Reader R;
    R.Data = (const uint8_t*)Out.data();
    R.Size = Out.size();
    const uint8_t Found = R.U8();
    if (!R.Ok) {
        Error = "server unreachable";
        return -1;
    }
    if (Found == 0) return 1;
    Target = R.U32();
    Name = R.LenPrefixed();
    Flags = R.U8();
    if (!R.Ok) {
        Error = "server unreachable";
        return -1;
    }
    if ((Flags & 2) != 0) return 2;
    return 0;
}

bool FriendsClient::CallPresenceWithRetry(const std::string& Mode, uint8_t& OutKind, std::string& Out, int& Status) {
    bool Ok = CallAuthed(FriendsDetail::KindPresence, Mode, OutKind, Out, Status);
    if (Ok && OutKind == FriendsDetail::KindError && Status == 401) {
        Token.clear();
        std::string Error;
        if (Login(Error)) {
            OutKind = 0;
            Out.clear();
            Status = 0;
            Ok = Call(FriendsDetail::KindPresence, Mode, OutKind, Out, Status);
        }
    }
    return Ok;
}

bool FriendsClient::ParsePresence(const std::string& Out) {
    FriendsDetail::Reader R;
    R.Data = (const uint8_t*)Out.data();
    R.Size = Out.size();
    const uint16_t CountList = R.U16();
    ListCount = 0;
    for (uint32_t I = 0; CountList > I; ++I) {
        Entry E;
        E.Pid = R.U32();
        E.Name = R.LenPrefixed();
        E.Mode = R.LenPrefixed();
        const uint8_t Flags = R.U8();
        E.PidHex = FormatPid(E.Pid);
        E.Online = (Flags & 1) != 0;
        E.Mutual = (Flags & 2) != 0;
        if (MaxEntries > ListCount) List[ListCount++] = E;
    }
    const uint16_t CountReq = R.U16();
    RequestCount = 0;
    for (uint32_t I = 0; CountReq > I; ++I) {
        Entry E;
        E.Pid = R.U32();
        E.Name = R.LenPrefixed();
        E.PidHex = FormatPid(E.Pid);
        if (MaxEntries > RequestCount) Requests[RequestCount++] = E;
    }
    if (!R.Ok) {
        Message = "server unreachable";
        ListCount = 0;
        RequestCount = 0;
        return false;
    }
    Message.clear();
    return true;
}

void FriendsClient::HandleAdd(const std::string& Text) {
    const std::string Pseudo = Utils::Trim(Text);
    if (!FriendsDetail::ValidPseudo(Pseudo)) {
        Answer("add.res", "invalid", Pseudo, "2 to 10 characters: letters, digits, space, _ - .");
        return;
    }
    if (!EnsureSession()) {
        Answer("add.res", "error", Pseudo, Message);
        return;
    }
    uint32_t Target = 0;
    std::string Name;
    uint8_t Flags = 0;
    std::string Error;
    const int Lookup = LookupTarget(Pseudo, Target, Name, Flags, Error);
    if (Lookup == 1) {
        Answer("add.res", "notfound", Pseudo, "no player has this pseudo");
        return;
    }
    if (Lookup == 2) {
        Answer("add.res", "self", Name, "this is you");
        return;
    }
    if (Lookup != 0) {
        Answer("add.res", "error", Pseudo, Error);
        return;
    }
    uint8_t OutKind = 0;
    std::string Out;
    int Status = 0;
    std::string Req;
    FriendsDetail::AppendU32LE(Req, Target);
    OutKind = 0;
    Out.clear();
    Status = 0;
    if (!CallAuthed(FriendsDetail::KindRequest, Req, OutKind, Out, Status)) {
        Answer("add.res", "error", Name, "server unreachable");
        return;
    }
    if (OutKind == FriendsDetail::KindError) {
        Answer("add.res", "error", Name, FriendsDetail::StatusMessage(Status, Out));
        return;
    }
    if (OutKind != FriendsDetail::KindRequestOk) {
        Answer("add.res", "error", Name, "server unreachable");
        return;
    }
    const bool FriendsNow = !Out.empty() && Out[0] == 1;
    const std::string State = (Flags & 1) != 0 ? "online now" : "not online now";
    const std::string Follow = FriendsNow ? "you are friends now" : "request sent, they must accept";
    Answer("add.res", "ok", Name, "added (" + State + "); " + Follow);
}

void FriendsClient::HandleRemove(const std::string& Text) {
    const std::string Wanted = Utils::ToLower(Utils::Trim(Text));
    bool Found = false;
    uint32_t Target = 0;
    std::string Name;
    for (int I = 0; ListCount > I; ++I) {
        if (List[I].PidHex == Wanted || Utils::ToLower(List[I].Name) == Wanted) {
            Found = true;
            Target = List[I].Pid;
            Name = List[I].Name;
            break;
        }
    }
    if (!Found) {
        Answer("remove.res", "notfound", Utils::Trim(Text), "not in your list");
        return;
    }
    std::string Req;
    FriendsDetail::AppendU32LE(Req, Target);
    uint8_t OutKind = 0;
    std::string Out;
    int Status = 0;
    if (!CallAuthed(FriendsDetail::KindCancel, Req, OutKind, Out, Status)) {
        Answer("remove.res", "error", Name, "server unreachable");
        return;
    }
    if (OutKind == FriendsDetail::KindError) {
        Answer("remove.res", "error", Name, FriendsDetail::StatusMessage(Status, Out));
        return;
    }
    Answer("remove.res", "ok", Name, "removed");
}

void FriendsClient::HandleAnswer(const std::string& Text, bool Accept) {
    const char* File = Accept ? "accept.res" : "decline.res";
    const std::string Wanted = Utils::ToLower(Utils::Trim(Text));
    bool Found = false;
    uint32_t Target = 0;
    std::string Name;
    for (int I = 0; RequestCount > I; ++I) {
        if (Requests[I].PidHex == Wanted || Utils::ToLower(Requests[I].Name) == Wanted) {
            Found = true;
            Target = Requests[I].Pid;
            Name = Requests[I].Name;
            break;
        }
    }
    if (!Found) {
        Answer(File, "notfound", Utils::Trim(Text), "no such request");
        return;
    }
    std::string Req;
    FriendsDetail::AppendU32LE(Req, Target);
    Req += char(Accept ? 1 : 0);
    uint8_t OutKind = 0;
    std::string Out;
    int Status = 0;
    if (!CallAuthed(FriendsDetail::KindAnswer, Req, OutKind, Out, Status)) {
        Answer(File, "error", Name, "server unreachable");
        return;
    }
    if (OutKind == FriendsDetail::KindError) {
        if (Status == 404)
            Answer(File, "gone", Name, "this request is gone");
        else
            Answer(File, "error", Name, FriendsDetail::StatusMessage(Status, Out));
        return;
    }
    Answer(File, "ok", Name, Accept ? "accepted, you are friends now" : "declined");
}

void FriendsClient::SyncFromServer() {
    const std::string Mode = ReadOwnMode();
    uint8_t OutKind = 0;
    std::string Out;
    int Status = 0;
    const bool Ok = CallPresenceWithRetry(Mode, OutKind, Out, Status);
    if (!Ok) {
        if (Message.empty()) Message = "server unreachable";
        ListCount = 0;
        RequestCount = 0;
        return;
    }
    if (OutKind == FriendsDetail::KindError) {
        Message = Status == 401 ? "session expired" : FriendsDetail::StatusMessage(Status, Out);
        if (Status == 401) Token.clear();
        ListCount = 0;
        RequestCount = 0;
        return;
    }
    if (OutKind != FriendsDetail::KindPresenceOk) {
        Message = "server unreachable";
        ListCount = 0;
        RequestCount = 0;
        return;
    }
    ParsePresence(Out);
}

void FriendsClient::RemoveStaleFriendFiles() {
    const std::string Own = FormatPid(Pid);
    std::error_code Ec;
    for (const auto& Item : std::filesystem::directory_iterator(Dir, Ec)) {
        if (Ec) break;
        if (Item.path().extension().string() != ".txt") continue;
        const std::string Stem = Item.path().stem().string();
        if (!Utils::IsHexOfLength(Stem, 8) || Stem == Own) continue;
        bool Keep = false;
        for (int I = 0; ListCount > I; ++I) {
            if (List[I].Online && List[I].Mutual && List[I].PidHex == Stem) Keep = true;
        }
        if (!Keep) {
            std::error_code Ec2;
            std::filesystem::remove(Item.path(), Ec2);
        }
    }
}

void FriendsClient::WriteFriendFiles() {
    const std::string ZeroMode(88, '0');
    for (int I = 0; ListCount > I; ++I) {
        if (!List[I].Online || !List[I].Mutual) continue;
        const std::string Mode = Utils::IsHexOfLength(List[I].Mode, 88) ? List[I].Mode : ZeroMode;
        FriendsDetail::WriteAtomicFile(Dir / (List[I].PidHex + ".txt"),
                                       "pid=" + List[I].PidHex + "\nname=" + List[I].Name + "\nmode=" + Mode + "\n");
    }
    RemoveStaleFriendFiles();
}

void FriendsClient::WriteState() {
    std::sort(List, List + ListCount,
              [](const Entry& A, const Entry& B) { return Utils::ToLower(B.Name) > Utils::ToLower(A.Name); });
    std::string State;
    for (int I = 0; ListCount > I; ++I) {
        State += "friend|" + List[I].PidHex + "|" + List[I].Name + "|" +
                 ((List[I].Online && List[I].Mutual) ? "1" : "0") + "\n";
    }
    for (int I = 0; RequestCount > I; ++I) {
        State += "request|" + Requests[I].PidHex + "|" + Requests[I].Name + "\n";
    }
    State += "msg|" + Utils::CleanOneLine(Message) + "\n";
    FriendsDetail::WriteAtomicFile(Dir / "state.res", State);
}

void FriendsClient::Step() {
    std::string Cmd = TakeCommand("add.cmd");
    if (!Cmd.empty()) HandleAdd(Cmd);
    Cmd = TakeCommand("remove.cmd");
    if (!Cmd.empty()) HandleRemove(Cmd);
    Cmd = TakeCommand("accept.cmd");
    if (!Cmd.empty()) HandleAnswer(Cmd, true);
    Cmd = TakeCommand("decline.cmd");
    if (!Cmd.empty()) HandleAnswer(Cmd, false);
    SyncFromServer();
    WriteFriendFiles();
    WriteState();
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
