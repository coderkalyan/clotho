// 7.5.1: initializing from an array of dynamic arrays copies the subarrays too.
module test;
  int a[][];
  int b[][];
  initial begin
    a = new[1];
    a[0] = new[2];
    a[0][0] = 1;
    b = new[1](a);
    a[0][0] = 5;
    a[0] = new[4](a[0]);
    $display("%0d: %0d", a[0].size(), a[0][0]);
    $display("%0d: %0d", b[0].size(), b[0][0]);
  end
endmodule
