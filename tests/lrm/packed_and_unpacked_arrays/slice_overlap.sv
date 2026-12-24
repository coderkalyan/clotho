module top;
  int a [0:3] = '{10, 11, 12, 13};
  int b [0:3] = '{10, 11, 12, 13};
  int i, j;
  initial begin
    i = 1;
    j = 0;
    a[i +: 3] = a[j +: 3];
    b[j +: 3] = b[i +: 3];
    $display("up %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    $display("down %0d %0d %0d %0d", b[0], b[1], b[2], b[3]);
  end
endmodule
