// 28.3.2, 28.12.2: highz1 or highz0 gives z in place of that value, and L or H in place of x.
module top;
  logic i;
  wire o1, o2;
  nor (highz1, strong0) g1 (o1, i, 1'b0);
  and (strong1, highz0) g2 (o2, i, 1'b1);
  initial begin
    i = 1'b0;
    #1 $display("0 : nor=%v and=%v", o1, o2);
    i = 1'b1;
    #1 $display("1 : nor=%v and=%v", o1, o2);
    i = 1'bx;
    #1 $display("x : nor=%v and=%v", o1, o2);
  end
endmodule
