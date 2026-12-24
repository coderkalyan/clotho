// 20.5: $rtoi returns integer: 32 bits, signed.
module top;
  real r;
  longint wide;
  initial begin
    r = -7.9;
    wide = $rtoi(r);
    $display("bits %0d", $bits($rtoi(r)));
    $display("halved %0d", $rtoi(r) / 2);
    $display("widened %0d", wide);
  end
endmodule
