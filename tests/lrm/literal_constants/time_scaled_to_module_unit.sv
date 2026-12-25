// 5.8: the scale is the time unit of the module that holds the literal,
// including its order of magnitude, and not the precision or another unit.
`timescale 1ns/1ns
module unit_1ns;
  realtime v = 40ns;
endmodule
`timescale 10ns/1ns
module unit_10ns;
  realtime v = 40ns;
endmodule
`timescale 1us/1ns
module t;
  realtime v = 40ns;
  unit_1ns a ();
  unit_10ns b ();
  initial begin
    $display("1ns %f", a.v);
    $display("10ns %f", b.v);
    $display("1us %f", v);
  end
endmodule
