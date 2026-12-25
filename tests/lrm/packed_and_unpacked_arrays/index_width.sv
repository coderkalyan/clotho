module top;
  int a [0:4] = '{10, 11, 12, 13, 14};
  bit [1:0] k;
  initial begin
    k = 2'd3;
    $display("2-bit sum %0d", a[k + 2'd1]);
    $display("32-bit sum %0d", a[k + 1]);
    a[k + 2'd1] = 99;
    $display("written %0d %0d", a[0], a[4]);
  end
endmodule
