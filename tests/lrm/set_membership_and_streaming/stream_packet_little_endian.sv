// 11.4.14.4: the packet example; a length read by a << unpack sizes the payload of the same unpack.
module top;
  class Packet;
    int header;
    int len;
    byte payload [];
    int crc;
  endclass
  Packet sent, received;
  byte q [$], whole [$];
  initial begin
    sent = new;
    sent.header = 32'h01020304;
    sent.len = 2;
    sent.payload = new[2];
    sent.payload[0] = 8'hA1;
    sent.payload[1] = 8'hA2;
    sent.crc = 32'h0A0B0C0D;
    q = {<<byte{sent.header, sent.len, sent.payload, sent.crc}};
    $write("stream");
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
    whole = {<<byte{sent}};
    $display("whole object gives the same %b", whole == q);
    received = new;
    {<<byte{received.header, received.len, received.payload with [0 +: received.len], received.crc}} = q;
    $display("header %h len %0d crc %h", received.header, received.len, received.crc);
    $display("payload %0d", received.payload.size());
    foreach (received.payload[i]) $display("  %h", received.payload[i]);
  end
endmodule
