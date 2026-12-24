module top;
  int a [0:3] = '{1, 2, 3, 4};
  int i;
  initial begin
    i = 4;
    a[i] <= 99;
    i = 1;
    #1;
    $display("invalid then valid: %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    a[i] <= 55;
    i = 4;
    #1;
    $display("valid then invalid: %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
  end
endmodule
