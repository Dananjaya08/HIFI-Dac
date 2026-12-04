namespace HifiDac.Control.Protocol;

public abstract record CdcUpdate
{
    public abstract string Key { get; }
    public abstract string ToRequest();
}

public sealed record BandUpdate(EqBand Band) : CdcUpdate
{
    public override string Key => $"band:{Band.Index}";
    public override string ToRequest() => CdcProtocol.SetBandRequest(Band);
}

public sealed record PreampUpdate(double GainDb) : CdcUpdate
{
    public override string Key => "preamp";
    public override string ToRequest() => CdcProtocol.SetPreampRequest(GainDb);
}

public sealed record StageUpdate(StageSettings Stage) : CdcUpdate
{
    public override string Key => "stage";
    public override string ToRequest() => CdcProtocol.SetStageRequest(Stage);
}
