// A ref port refers to the connected variable itself, so force and release
// through the port act on the variable that the delayed assignment drives.
module forcer(ref logic [7:0] r);
  initial begin
    #10 force r = 8'hff;
    #20 release r;
  end
endmodule

module top;
  logic [7:0] a, v;
  assign #5 v = a;
  forcer f(v);
  initial begin
    a = 8'h11;
    #15 a = 8'h22;
    #10 $display("forced v=%h", v);
    #15 $display("released v=%h", v);
    $finish;
  end
endmodule
