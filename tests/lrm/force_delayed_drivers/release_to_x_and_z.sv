// The forced value and the right-hand side differ only in bits that are x or z
// on the right-hand side. They are still different values.
module top;
  logic [3:0] a, v;
  assign #5 v = a;
  initial begin
    a = 4'bx0z1;
    #10 force v = 4'b1011;
    #10 $display("forced v=%b", v);
    release v;
    #10 $display("released v=%b", v);
    $finish;
  end
endmodule
