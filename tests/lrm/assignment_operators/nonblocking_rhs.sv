// 11.3.6: the assignment inside the expression is blocking, even in a nonblocking assignment.
module top;
  int a, q;
  initial begin
    q <= (a = 5);
    $display("a=%0d q=%0d", a, q);
    #1 $display("a=%0d q=%0d", a, q);
  end
endmodule
