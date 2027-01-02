// A force made through a ref port is ended by a release that uses the name of
// the connected variable.
module forcer(ref logic [7:0] r);
  initial #10 force r = 8'hff;
endmodule

module top;
  logic [7:0] a, v;
  assign #5 v = a;
  forcer f(v);
  initial begin
    a = 8'h11;
    #20 $display("forced v=%h", v);
    release v;
    #10 $display("released v=%h", v);
    $finish;
  end
endmodule
