// 7.10, 7.4.6: == and != compare queues, or slices of them, by their elements.
module top;
  int a[$] = {1, 2, 3};
  int b[$] = {1, 2, 3};
  int c[$] = {2, 3};

  initial begin
    $display("same %0d %0d", a == b, a != b);
    b[2] = 9;
    $display("last differs %0d %0d", a == b, a != b);
    $display("slice %0d", a[1:2] == c);
  end
endmodule
