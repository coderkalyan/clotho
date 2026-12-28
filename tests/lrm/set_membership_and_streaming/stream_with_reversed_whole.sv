// Ruling on 11.4.14.3 with 11.4.14.4: if several lengths agree with the bytes they take, that of the whole source is used.
// The first three bytes agree with a length of 1, all four with a length of 2.
module top;
  byte src [$] = '{8'hC1, 8'h22, 8'h01, 8'h02};
  byte len, crc, payload [$];
  initial begin
    {<<byte{len, payload with [0 +: len], crc}} = src;
    $write("len %h payload %0d:", len, payload.size());
    foreach (payload[i]) $write(" %h", payload[i]);
    $write(" crc %h\n", crc);
  end
endmodule
