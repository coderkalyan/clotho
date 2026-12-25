module top;
  int a [0:3] = '{1, 2, 3, 4};
  int t [2];
  int i;
  initial begin
    i = 1;
    t = a[i:2];
    $display("%0d %0d", t[0], t[1]);
  end
endmodule
