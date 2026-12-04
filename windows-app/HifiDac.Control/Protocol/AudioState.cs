namespace HifiDac.Control.Protocol;

public sealed record EqBand(
    int Index,
    int Type,
    double FrequencyHz,
    double GainDb,
    double Q,
    bool Enabled);

public sealed record StageSettings(bool Enabled, double Width, double Crossfeed);

public sealed record AudioState(
    int SampleRate,
    int Bits,
    bool Streaming,
    double VolumeDb,
    bool Muted,
    int ActivePreset,
    string PresetName,
    double PreampDb,
    StageSettings Stage,
    IReadOnlyList<EqBand> Bands);

public sealed record PresetInfo(int Id, string Name);

public abstract record CdcResponse;

public sealed record AckResponse : CdcResponse;

public sealed record StateResponse(AudioState State) : CdcResponse;

public sealed record PresetListResponse(int ActivePreset, IReadOnlyList<PresetInfo> Presets) : CdcResponse;

public sealed class CdcProtocolException(string errorCode) : Exception($"Device returned CDC error '{errorCode}'.")
{
    public string ErrorCode { get; } = errorCode;
}
