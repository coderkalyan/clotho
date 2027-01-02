// An update that arrives during the force becomes the assignment's delivered
// value. The release shows it in the same time step, with no further delay.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) $display("%0d v=%h", $time, v);
  initial begin
    a = 8'h11;
    #10 force v = 8'hff;
    #10 a = 8'h22;
    #20 release v;
    #10 $finish;
  end
endmodule
