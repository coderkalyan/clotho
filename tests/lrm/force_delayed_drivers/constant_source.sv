// A constant right-hand side is propagated once, from time zero. A force that
// covers that one update must not lose it.
module top;
  logic [7:0] v;
  assign #5 v = 8'h11;
  initial begin
    #2  force v = 8'hff;
    #8  $display("forced v=%h", v);
    #10 release v;
    #10 $display("released v=%h", v);
    $finish;
  end
endmodule
