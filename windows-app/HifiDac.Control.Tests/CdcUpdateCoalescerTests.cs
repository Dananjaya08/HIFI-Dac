using HifiDac.Control.Protocol;
using Xunit;

namespace HifiDac.Control.Tests;

public sealed class CdcUpdateCoalescerTests
{
    [Fact]
    public void KeepsOnlyLatestValueForEachBandAndPreservesOtherUpdates()
    {
        var coalescer = CreateSeededCoalescer();

        Assert.True(coalescer.Enqueue(new BandUpdate(new EqBand(2, 0, 500, 1, 1, true))));
        Assert.True(coalescer.Enqueue(new BandUpdate(new EqBand(2, 0, 800, 2, 1.2, true))));
        Assert.True(coalescer.Enqueue(new BandUpdate(new EqBand(4, 1, 1_000, 0, 0.7, true))));

        Assert.True(coalescer.TryDequeue(out var first));
        Assert.Equal(new EqBand(2, 0, 800, 2, 1.2, true), Assert.IsType<BandUpdate>(first).Band);
        Assert.True(coalescer.TryDequeue(out var second));
        Assert.Equal(4, Assert.IsType<BandUpdate>(second).Band.Index);
        Assert.False(coalescer.TryDequeue(out _));
    }

    [Fact]
    public void DoesNotQueueUnchangedValuesAndCancelsAChangeRevertedToLastSent()
    {
        var coalescer = CreateSeededCoalescer();
        var unchanged = new EqBand(1, 0, 100, 0, 1, false);

        Assert.False(coalescer.Enqueue(new BandUpdate(unchanged)));

        var changed = unchanged with { FrequencyHz = 400 };
        Assert.True(coalescer.Enqueue(new BandUpdate(changed)));
        Assert.False(coalescer.Enqueue(new BandUpdate(unchanged)));
        Assert.False(coalescer.TryDequeue(out _));
    }

    [Fact]
    public void CoalescesPreampAndStageIndependently()
    {
        var coalescer = CreateSeededCoalescer();

        Assert.True(coalescer.Enqueue(new PreampUpdate(-2)));
        Assert.True(coalescer.Enqueue(new StageUpdate(new StageSettings(true, 1.2, 0.2))));
        Assert.True(coalescer.Enqueue(new PreampUpdate(-4)));

        Assert.True(coalescer.TryDequeue(out var preamp));
        Assert.Equal(-4, Assert.IsType<PreampUpdate>(preamp).GainDb);
        Assert.True(coalescer.TryDequeue(out var stage));
        Assert.Equal(new StageSettings(true, 1.2, 0.2), Assert.IsType<StageUpdate>(stage).Stage);
    }

    [Fact]
    public void AllowsRetryingAnUpdateAfterDeviceRejectedIt()
    {
        var coalescer = CreateSeededCoalescer();
        var update = new BandUpdate(new EqBand(1, 0, 400, 2, 1, true));

        Assert.True(coalescer.Enqueue(update));
        Assert.True(coalescer.TryDequeue(out var dispatched));
        coalescer.MarkFailed(dispatched!);

        Assert.True(coalescer.Enqueue(update));
    }

    private static CdcUpdateCoalescer CreateSeededCoalescer()
    {
        var bands = Enumerable.Range(0, 15)
            .Select(index => new EqBand(index, 0, 100, 0, 1, false))
            .ToArray();
        var state = new AudioState(
            48_000, 24, false, 0, false, 0, "Flat", 0,
            new StageSettings(false, 1, 0), bands);
        var coalescer = new CdcUpdateCoalescer();
        coalescer.Seed(state);
        return coalescer;
    }
}
