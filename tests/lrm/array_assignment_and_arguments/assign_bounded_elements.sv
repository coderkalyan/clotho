module top;
  int a [][$:1];
  int b [][$];
  initial begin
    b = new[1];
    b[0] = '{1, 2, 3};
    a = b;
    $display("%0d: %0d: %0d %0d", a.size(), a[0].size(), a[0][0], a[0][1]);
    $finish;
  end
endmodule
