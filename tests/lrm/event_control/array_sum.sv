// 9.4.2: a built-in method that references an array's elements is reevaluated
// when an element changes, not only when the size does.
module top;
  int a [3] = '{1, 2, 3};

  always @(a.sum()) $display("change at %0d", $time);

  initial begin
    #1 a[1] = 5;
    #1 a[2] = 4;
  end
endmodule
