// 11.4.14.4: the bits of a later fixed-size item are set aside before the elements of the greedy item are counted.
module top;
  byte h, t;
  shortint p [$];
  initial begin
    {>>{h, p, t}} = 32'h01020304;
    $display("%h %0d: %h %h", h, p.size(), p[0], t);
  end
endmodule
