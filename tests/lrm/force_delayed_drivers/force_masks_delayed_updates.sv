// A force overrides a delayed continuous assignment: neither an update already
// in flight when the force executes nor one started during the force is seen.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) $display("%0d change v=%h", $time, v);
  initial begin
    a = 8'h00;
    #10 a = 8'h11;
    #2  force v = 8'hff;
    #8  a = 8'h22;
    #10 $display("%0d v=%h", $time, v);
    $finish;
  end
endmodule
