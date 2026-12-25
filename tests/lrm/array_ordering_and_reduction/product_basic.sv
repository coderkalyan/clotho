// 7.12.3: product() multiplies the elements, or the values of the with expression.
module top;
  int a[] = '{2, 3, 4};
  int y;
  initial begin
    y = a.product();
    $display("plain %0d", y);
    y = a.product() with (item + 1);
    $display("with %0d", y);
  end
endmodule
