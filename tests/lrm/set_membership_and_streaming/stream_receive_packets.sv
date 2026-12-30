// 11.4.14.4: packets sent as in the packet example, each received from its own part of a queue.
module top;
  byte stream [$], q [$], payload [];
  int header, len, crc;
  int wrong = 0;
  initial begin
    for (int i = 0; i < 40; i++) begin
      payload = new [100];
      foreach (payload[k]) payload[k] = byte'(k + i);
      header = i;
      len = 100;
      crc = 32'hC000_0000 + i;
      q = {<<byte{header, len, payload, crc}};
      stream = {stream, q};
    end
    for (int i = 0; i < 40; i++) begin
      {<<byte{header, len, payload with [0 +: len], crc}} = stream[0 : 111];
      stream = stream[12 + len : $];
      if (header != i || len != 100 || crc != 32'hC000_0000 + i) wrong++;
      foreach (payload[k]) if (payload[k] != byte'(k + i)) wrong++;
    end
    $display("%0d wrong, %0d bytes left", wrong, stream.size());
  end
endmodule
