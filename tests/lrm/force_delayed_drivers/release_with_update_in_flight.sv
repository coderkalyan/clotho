// The release executes while an update is in flight. The variable first returns
// to the value delivered so far, and the update arrives at its original time.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) $display("%0d v=%h", $time, v);
  initial begin
    a = 8'h11;
    #10 force v = 8'hff;
    #10 a = 8'h22;
    #2  release v;
    #10 $finish;
  end
endmodule
