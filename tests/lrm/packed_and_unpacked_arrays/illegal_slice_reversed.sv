module top;
  int a [3:0] = '{13, 12, 11, 10};
  int t [2];
  initial begin
    t = a[0:1];
    $display("%0d %0d", t[0], t[1]);
  end
endmodule
