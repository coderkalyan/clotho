// An update is in flight before the force, and the force is released before
// the update is due. The update keeps its original arrival time.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  always @(v) $display("%0d v=%h", $time, v);
  initial begin
    a = 8'h00;
    #10 a = 8'h11;
    #2  force v = 8'hff;
    #1  release v;
    #10 $finish;
  end
endmodule
