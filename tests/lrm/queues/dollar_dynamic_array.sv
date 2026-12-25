// 6.20.7, A.8.4 footnote 47: $ is legal only in a select of a queue. A dynamic
// array is not one.
module top;
  int d[] = '{1, 2, 3};
  int x;

  initial begin
    x = d[$];
    $display("%0d", x);
  end
endmodule
