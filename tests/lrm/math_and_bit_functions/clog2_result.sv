// 20.8.1: $clog2 returns integer: 32 bits, signed, and x when any bit of the
// argument is unknown.
module top;
  logic [7:0] v;
  initial begin
    v = 8'd8;
    $display("bits %0d", $bits($clog2(v)));
    $display("difference %0d", $clog2(v) - 5);
    v = 8'bxxxxxxxx;
    $display("all x %0d", $clog2(v));
    v = 8'b0001000z;
    $display("one z %0d", $clog2(v));
  end
endmodule
