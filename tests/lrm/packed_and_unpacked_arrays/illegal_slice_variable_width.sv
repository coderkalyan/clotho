module top;
  int a [0:3] = '{1, 2, 3, 4};
  int t [2];
  int n;
  initial begin
    n = 2;
    t = a[1 +: n];
    $display("%0d %0d", t[0], t[1]);
  end
endmodule
