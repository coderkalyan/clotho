// A pulse shorter than the delay occurs during the force, and the release comes
// before the cancelled update would have arrived. The pulse never appears.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) $display("%0d v=%h", $time, v);
  initial begin
    a = 8'h11;
    #10 force v = 8'hff;
    #10 a = 8'h22;
    #2  a = 8'h11;
    #2  release v;
    #10 $finish;
  end
endmodule
