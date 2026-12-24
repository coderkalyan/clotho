// 28.8: the first delay is for turning on and the second for turning off, whichever way
// the control moves to do so.
module top;
  logic c1 = 1'b0, c0 = 1'b1;
  wire a, b1, b0;
  assign a = 1'b1;
  tranif1 #(3, 5) t1 (a, b1, c1);
  tranif0 #(3, 5) t2 (a, b0, c0);
  initial begin
    #10 c1 = 1'b1; c0 = 1'b0;
    #2 $display("on+2  tranif1=%b tranif0=%b", b1, b0);
    #2 $display("on+4  tranif1=%b tranif0=%b", b1, b0);
    #6 c1 = 1'b0; c0 = 1'b1;
    #4 $display("off+4 tranif1=%b tranif0=%b", b1, b0);
    #2 $display("off+6 tranif1=%b tranif0=%b", b1, b0);
  end
endmodule
