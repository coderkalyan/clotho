module top;
  int a [0:2];
  initial begin
    a = '{1, 2, 3};
    a = {a[2], a[0:1]};
    $display("%0d %0d %0d", a[0], a[1], a[2]);
    $finish;
  end
endmodule
