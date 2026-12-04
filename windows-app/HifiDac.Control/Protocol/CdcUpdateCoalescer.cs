namespace HifiDac.Control.Protocol;

public sealed class CdcUpdateCoalescer
{
    private readonly LinkedList<CdcUpdate> _pending = new();
    private readonly Dictionary<string, LinkedListNode<CdcUpdate>> _pendingByKey = new(StringComparer.Ordinal);
    private readonly Dictionary<string, CdcUpdate> _lastSentByKey = new(StringComparer.Ordinal);

    public void Seed(AudioState state)
    {
        ArgumentNullException.ThrowIfNull(state);
        _pending.Clear();
        _pendingByKey.Clear();
        _lastSentByKey.Clear();

        foreach (var band in state.Bands)
        {
            var update = new BandUpdate(band);
            _lastSentByKey.Add(update.Key, update);
        }

        var preamp = new PreampUpdate(state.PreampDb);
        var stage = new StageUpdate(state.Stage);
        _lastSentByKey.Add(preamp.Key, preamp);
        _lastSentByKey.Add(stage.Key, stage);
    }

    public bool Enqueue(CdcUpdate update)
    {
        ArgumentNullException.ThrowIfNull(update);
        _ = update.ToRequest();

        if (_pendingByKey.TryGetValue(update.Key, out var existingNode))
        {
            if (existingNode.Value == update)
            {
                return false;
            }

            if (_lastSentByKey.TryGetValue(update.Key, out var lastSent) && lastSent == update)
            {
                _pending.Remove(existingNode);
                _pendingByKey.Remove(update.Key);
                return false;
            }

            existingNode.Value = update;
            return true;
        }

        if (_lastSentByKey.TryGetValue(update.Key, out var previous) && previous == update)
        {
            return false;
        }

        var node = _pending.AddLast(update);
        _pendingByKey.Add(update.Key, node);
        return true;
    }

    public bool TryDequeue(out CdcUpdate? update)
    {
        if (_pending.First is not { } node)
        {
            update = null;
            return false;
        }

        _pending.RemoveFirst();
        _pendingByKey.Remove(node.Value.Key);
        _lastSentByKey[node.Value.Key] = node.Value;
        update = node.Value;
        return true;
    }

    public void MarkFailed(CdcUpdate update)
    {
        ArgumentNullException.ThrowIfNull(update);
        if (_lastSentByKey.TryGetValue(update.Key, out var lastSent) && lastSent == update)
        {
            _lastSentByKey.Remove(update.Key);
        }
    }
}
