// A release schedules the change back to the delivered value. A new force in
// the same time step overrides that change, and a later release still restores
// the delivered value.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  initial begin
    a = 8'h11;
    #10 force v = 8'hff;
    #10 release v;
    force v = 8'h33;
    #1  $display("forced again v=%h", v);
    #9  release v;
    #1  $display("released v=%h", v);
    $finish;
  end
endmodule
