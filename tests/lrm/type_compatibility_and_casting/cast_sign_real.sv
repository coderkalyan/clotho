// A sign cast takes an integral operand, not a real.
module top;
  real x = 1.5;
  int y;
  initial begin
    y = signed'(x);
    $display("done");
  end
endmodule
