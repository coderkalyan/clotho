// A size cast takes an integral operand, not a real.
module top;
  real r = 1.5;
  int y;
  initial begin
    y = 32'(r);
    $display("done");
  end
endmodule
