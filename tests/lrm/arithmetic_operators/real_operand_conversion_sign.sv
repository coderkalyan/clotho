// 11.8.2, 11.4.3.1: an operand converted to real is read by its own sign.
module test;
  real rone = 1.0;
  logic signed [7:0] s = 8'shff;
  logic        [7:0] u = 8'hff;
  initial begin
    $display("1.0 * signed ff = %0.1f", rone * s);
    $display("1.0 * unsigned ff = %0.1f", rone * u);
  end
endmodule
