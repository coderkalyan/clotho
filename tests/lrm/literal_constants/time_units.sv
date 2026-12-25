// 5.8: a time literal is a value in s, ms, us, ns, ps or fs, scaled to the
// current time unit, which is 1 ns here. Its digits may hold underscores.
`timescale 1ns/1fs
module t;
  initial begin
    $display("s %f", 1s);
    $display("ms %f", 2ms);
    $display("us %f", 3us);
    $display("ns %f", 4.5ns);
    $display("ps %f", 5ps);
    $display("fs %f", 6fs);
    $display("underscore %f", 1_500ps);
  end
endmodule
