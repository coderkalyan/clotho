// During the force the right-hand side changes to exactly the forced value. It
// differs from the value last delivered, so an update is still scheduled.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) $display("%0d v=%h", $time, v);
  initial begin
    a = 8'h11;
    #10 force v = 8'h22;
    #10 a = 8'h22;
    #2  release v;
    #10 $finish;
  end
endmodule
