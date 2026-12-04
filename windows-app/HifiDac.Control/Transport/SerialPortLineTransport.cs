using System.IO.Ports;
using System.Text;

namespace HifiDac.Control.Transport;

public sealed class SerialPortLineTransport : IAsyncDisposable
{
    private const int MaxResponseLineLength = 16 * 1024;
    private readonly byte[] _readBuffer = new byte[512];
    private readonly MemoryStream _partialLine = new();
    private SerialPort? _port;
    private int _readOffset;
    private int _readCount;

    public SerialPortLineTransport(string portName)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(portName);
        _port = new SerialPort(portName, 115_200, Parity.None, 8, StopBits.One)
        {
            DtrEnable = true,
            Handshake = Handshake.None
        };
    }

    public Task OpenAsync(CancellationToken cancellationToken = default)
    {
        cancellationToken.ThrowIfCancellationRequested();
        (_port ?? throw new ObjectDisposedException(nameof(SerialPortLineTransport))).Open();
        return Task.CompletedTask;
    }

    public async Task<string> ExchangeAsync(
        string request,
        TimeSpan timeout,
        CancellationToken cancellationToken = default)
    {
        var port = _port ?? throw new ObjectDisposedException(nameof(SerialPortLineTransport));
        using var timeoutSource = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
        timeoutSource.CancelAfter(timeout);

        try
        {
            var bytes = Encoding.UTF8.GetBytes(request + "\n");
            await port.BaseStream.WriteAsync(bytes, timeoutSource.Token).ConfigureAwait(false);
            await port.BaseStream.FlushAsync(timeoutSource.Token).ConfigureAwait(false);
            return await ReadLineAsync(port.BaseStream, timeoutSource.Token).ConfigureAwait(false);
        }
        catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested)
        {
            _partialLine.SetLength(0);
            _readOffset = 0;
            _readCount = 0;
            port.DiscardInBuffer();
            throw new TimeoutException($"No CDC response was received within {timeout.TotalMilliseconds:0} ms.");
        }
    }

    public ValueTask DisposeAsync()
    {
        var port = Interlocked.Exchange(ref _port, null);
        if (port is not null)
        {
            port.Close();
            port.Dispose();
        }
        _partialLine.Dispose();
        return ValueTask.CompletedTask;
    }

    private async Task<string> ReadLineAsync(Stream stream, CancellationToken cancellationToken)
    {
        while (true)
        {
            if (_readOffset < _readCount)
            {
                var newlineOffset = Array.IndexOf(_readBuffer, (byte)'\n', _readOffset, _readCount - _readOffset);
                var end = newlineOffset >= 0 ? newlineOffset : _readCount;
                _partialLine.Write(_readBuffer, _readOffset, end - _readOffset);
                _readOffset = newlineOffset >= 0 ? newlineOffset + 1 : _readCount;

                if (_partialLine.Length > MaxResponseLineLength)
                {
                    _partialLine.SetLength(0);
                    throw new InvalidDataException("CDC response exceeded the maximum line length.");
                }

                if (newlineOffset >= 0)
                {
                    var length = checked((int)_partialLine.Length);
                    var line = Encoding.UTF8.GetString(_partialLine.GetBuffer(), 0, length).TrimEnd('\r');
                    _partialLine.SetLength(0);
                    return line;
                }
            }

            _readCount = await stream.ReadAsync(_readBuffer, cancellationToken).ConfigureAwait(false);
            _readOffset = 0;
            if (_readCount == 0)
            {
                throw new EndOfStreamException("The CDC serial port closed before a response line arrived.");
            }
        }
    }
}
