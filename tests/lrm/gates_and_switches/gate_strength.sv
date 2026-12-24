// 28.3.2: strength1 applies to an output of 1 and strength0 to an output of 0, in either order.
module top;
  logic i;
  wire o1, o2, o3;
  buf (pull1, weak0) g1 (o1, i);
  and (weak0, pull1) g2 (o2, i, 1'b1);
  not (pull1, weak0) g3 (o3, i);
  initial begin
    i = 1'b0;
    #1 $display("0 : %v %v %v", o1, o2, o3);
    i = 1'b1;
    #1 $display("1 : %v %v %v", o1, o2, o3);
    i = 1'bx;
    #1 $display("x : %v %v %v", o1, o2, o3);
  end
endmodule
