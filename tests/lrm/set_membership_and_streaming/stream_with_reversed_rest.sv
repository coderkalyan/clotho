// Ruling on 11.4.14.3 with 11.4.14.4: a last array without a with takes all that is left, so the whole source is reversed.
module top;
  byte src [$] = '{8'hEE, 8'hC1, 8'h22, 8'h11, 8'h02};
  byte len, crc, payload [$], rest [$];
  initial begin
    {<<byte{len, payload with [0 +: len], crc, rest}} = src;
    $write("len %h payload %0d:", len, payload.size());
    foreach (payload[i]) $write(" %h", payload[i]);
    $write(" crc %h rest %0d:", crc, rest.size());
    foreach (rest[i]) $write(" %h", rest[i]);
    $write("\n");
  end
endmodule
