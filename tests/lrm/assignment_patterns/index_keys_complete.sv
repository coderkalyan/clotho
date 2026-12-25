// 10.9.1: index keys alone suffice when they cover every element, in any order.
module top;
  int a [3];
  initial begin
    a = '{2:30, 0:10, 1:20};
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
