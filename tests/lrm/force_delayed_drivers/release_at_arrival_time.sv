// The release executes in the time step in which an update arrives. In either
// order of the two events the variable ends the time step with the new value.
module top;
  logic [7:0] a, v;
  assign #5 v = a;
  initial begin
    a = 8'h11;
    #10 force v = 8'hff;
    #10 a = 8'h22;
    #5  release v;
    #1  $display("%0d v=%h", $time, v);
    #10 $display("%0d v=%h", $time, v);
    $finish;
  end
endmodule
