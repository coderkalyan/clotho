// An operand change that leaves the pending value as it was does not restart the delay.
module top;
  logic a, b, v;
  wire y;
  assign #10 y = a | b;
  assign #10 v = a | b;
  initial begin
    a = 0; b = 0;
    #20 a = 1;
    #4 b = 1;
    #5 $display("29 y=%b v=%b", y, v);
    #2 $display("31 y=%b v=%b", y, v);
  end
endmodule
