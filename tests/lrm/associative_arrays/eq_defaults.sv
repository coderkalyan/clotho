// 7.9.11, 11.4.5: equality compares entries; a default is not one.
module top;
  int a[int] = '{1: 5, default: 1};
  int b[int] = '{1: 5, default: 2};
  int c[int] = '{1: 5, 2: 1};
  initial begin
    $display("other default %0d", a == b);
    $display("entry equal to the default %0d", a == c);
  end
endmodule
