module top;
  int a [4] = '{1, 2, 3, 4};
  real r;
  initial begin
    r = 1.0;
    $display("%0d", a[r]);
  end
endmodule
