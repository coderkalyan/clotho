// 20.5: $realtobits gives the IEEE 754 double pattern as an unsigned 64-bit
// vector, not the numeric value.
module top;
  real r;
  logic [71:0] wide;
  initial begin
    r = -2.5;
    $display("-2.5 %h", $realtobits(r));
    r = 0.1;
    $display("0.1 %h", $realtobits(r));
    r = -1.0;
    wide = $realtobits(r);
    $display("bits %0d", $bits($realtobits(r)));
    $display("widened %h", wide);
  end
endmodule
