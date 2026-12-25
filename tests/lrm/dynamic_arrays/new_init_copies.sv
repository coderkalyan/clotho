// 7.5.1: the initialization expression supplies values; the two arrays stay separate.
module test;
  int a[];
  int b[];
  initial begin
    a = new[2];
    a[0] = 1;
    a[1] = 2;
    b = new[2](a);
    a[0] = 8;
    b[1] = 9;
    $display("%0d %0d", a[0], a[1]);
    $display("%0d %0d", b[0], b[1]);
  end
endmodule
