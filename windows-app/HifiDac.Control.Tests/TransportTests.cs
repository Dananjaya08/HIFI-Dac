using System.Text;
using System.Threading.Channels;
using HifiDac.Control.Transport;
using Xunit;

namespace HifiDac.Control.Tests;

public sealed class TransportTests
{
    [Fact]
    public async Task LateResponseIsDiscardedBeforeNextRequest()
    {
        var stream = new TestDuplexStream();
        stream.OnWrite = request =>
        {
            if (request == "request-2\n")
            {
                stream.EnqueueResponse("{\"ok\":true,\"request\":2}\n");
            }
        };
        await using var transport = new SerialPortLineTransport(stream, stream.DiscardInput);

        await Assert.ThrowsAsync<TimeoutException>(() =>
            transport.ExchangeAsync("request-1", TimeSpan.FromMilliseconds(20)));

        stream.EnqueueResponse("{\"ok\":true,\"request\":1}\n");
        var response = await transport.ExchangeAsync("request-2", TimeSpan.FromMilliseconds(200));

        Assert.Equal("{\"ok\":true,\"request\":2}", response);
        Assert.Equal(new[] { "request-1\n", "request-2\n" }, stream.Writes);
    }

    [Theory]
    [InlineData("USB\\VID_303A&PID_8104&MI_00\\7&123", true)]
    [InlineData("USB\\VID_303A&PID_8104\\S3DAC", true)]
    [InlineData("USB\\VID_1A86&PID_7523\\CH343", false)]
    [InlineData("USB\\VID_303A&PID_8105&MI_00\\OTHER", false)]
    public void DetectsCdcHardwareIdIncludingCompositeInterfaces(string pnpDeviceId, bool expected)
    {
        Assert.Equal(expected, SerialPortCatalog.IsCdcDeviceId(pnpDeviceId));
    }

    [Theory]
    [InlineData("USB Serial Device (COM5)", "COM5")]
    [InlineData("USB Serial Device (COM12)", "COM12")]
    [InlineData("USB Serial Device", null)]
    [InlineData("USB Serial Device (com3)", "COM3")]
    public void ParsesComPortFromWindowsDeviceName(string deviceName, string? expected)
    {
        Assert.Equal(expected, SerialPortCatalog.ParsePortName(deviceName));
    }

    [Fact]
    public void DisposedConnectionLifetimeIsReportedAsNotConnected()
    {
        var connectionLifetime = new CancellationTokenSource();
        connectionLifetime.Dispose();

        var exception = Assert.Throws<InvalidOperationException>(() =>
            CdcSerialClient.CreateLinkedRequestLifetime(CancellationToken.None, connectionLifetime));

        Assert.Contains("tidak terhubung", exception.Message, StringComparison.OrdinalIgnoreCase);
    }

    private sealed class TestDuplexStream : Stream
    {
        private readonly Channel<byte[]> _incoming = Channel.CreateUnbounded<byte[]>();
        private readonly List<string> _writes = [];
        private byte[]? _current;
        private int _currentOffset;

        public Action<string>? OnWrite { get; set; }

        public IReadOnlyList<string> Writes => _writes;

        public void EnqueueResponse(string response) =>
            _incoming.Writer.TryWrite(Encoding.UTF8.GetBytes(response));

        public void DiscardInput()
        {
            _current = null;
            _currentOffset = 0;
            while (_incoming.Reader.TryRead(out _))
            {
            }
        }

        public override bool CanRead => true;
        public override bool CanSeek => false;
        public override bool CanWrite => true;
        public override long Length => throw new NotSupportedException();
        public override long Position
        {
            get => throw new NotSupportedException();
            set => throw new NotSupportedException();
        }

        public override async ValueTask<int> ReadAsync(
            Memory<byte> buffer,
            CancellationToken cancellationToken = default)
        {
            if (_current is null)
            {
                _current = await _incoming.Reader.ReadAsync(cancellationToken);
                _currentOffset = 0;
            }

            var count = Math.Min(buffer.Length, _current.Length - _currentOffset);
            _current.AsMemory(_currentOffset, count).CopyTo(buffer);
            _currentOffset += count;
            if (_currentOffset == _current.Length)
            {
                _current = null;
                _currentOffset = 0;
            }
            return count;
        }

        public override ValueTask WriteAsync(
            ReadOnlyMemory<byte> buffer,
            CancellationToken cancellationToken = default)
        {
            cancellationToken.ThrowIfCancellationRequested();
            var request = Encoding.UTF8.GetString(buffer.Span);
            _writes.Add(request);
            OnWrite?.Invoke(request);
            return ValueTask.CompletedTask;
        }

        public override void Flush() { }
        public override Task FlushAsync(CancellationToken cancellationToken) => Task.CompletedTask;
        public override int Read(byte[] buffer, int offset, int count) => throw new NotSupportedException();
        public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
    }
}
