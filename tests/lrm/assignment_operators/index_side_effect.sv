// 11.3.6, 11.4.2: the index of a target can itself assign, and is made once per statement.
module top;
  int i;
  int a[4];
  initial begin
    i = 0;
    a[i++] = 7;
    a[i++] = 8;
    $display("i=%0d a=%0d %0d %0d %0d", i, a[0], a[1], a[2], a[3]);
    a[(i = 3)] = 9;
    $display("i=%0d a=%0d %0d %0d %0d", i, a[0], a[1], a[2], a[3]);
  end
endmodule
