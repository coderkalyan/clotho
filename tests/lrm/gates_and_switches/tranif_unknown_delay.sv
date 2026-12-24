// 28.8: a control transition to x or z takes the smaller of the two delays.
module top;
  logic c = 1'b0;
  wire a, b1, b2;
  assign a = 1'b1;
  tranif1 #(2, 6) t1 (a, b1, c);
  tranif1 #(6, 2) t2 (a, b2, c);
  initial begin
    #20 c = 1'bx;
    #1 $display("x+1 %b %b", b1, b2);
    #2 $display("x+3 %b %b", b1, b2);
    #17 c = 1'b0;
    #20 c = 1'bz;
    #1 $display("z+1 %b %b", b1, b2);
    #2 $display("z+3 %b %b", b1, b2);
  end
endmodule
