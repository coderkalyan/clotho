// 11.3.6: the expression of a procedural assign cannot contain an assignment.
module top;
  int a, b, q, r;
  initial begin
    b = 4;
    assign q = (a = b);
    force r = a + b;
    #1 a = 1;
    #1 $display("q=%0d r=%0d", q, r);
  end
endmodule
