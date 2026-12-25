// 7.12.3: sum() adds the elements, or the values of the with expression.
module top;
  int a[] = '{1, 2, 3, 4};
  int y;
  initial begin
    y = a.sum();
    $display("plain %0d", y);
    y = a.sum() with (item * item);
    $display("with %0d", y);
  end
endmodule
