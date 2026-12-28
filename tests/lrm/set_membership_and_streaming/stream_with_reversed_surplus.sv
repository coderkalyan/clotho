// Ruling on 11.4.14.3 with 11.4.14.4: a << unpack whose length is in the stream takes its bytes from the left end.
module top;
  byte src [$] = '{8'hC1, 8'h22, 8'h11, 8'h02, 8'h40};
  byte len, crc, payload [$];
  initial begin
    {<<byte{len, payload with [0 +: len], crc}} = src;
    $write("len %h payload %0d:", len, payload.size());
    foreach (payload[i]) $write(" %h", payload[i]);
    $write(" crc %h\n", crc);
  end
endmodule
