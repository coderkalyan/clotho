// 7.5: any unpacked dimension may be dynamic: the middle one, or the outer two around a
// fixed-size one.
module test;
  int a[2][][3];
  int b[][2][];
  initial begin
    a[1] = new[4];
    a[1][3][2] = 7;
    $display("%0d %0d %0d %0d", a[0].size(), a[1].size(), a[1][2][2], a[1][3][2]);
    b = new[3];
    b[1][1] = new[5];
    b[1][1][4] = 8;
    $display("%0d %0d %0d %0d", b.size(), b[1][0].size(), b[1][1].size(), b[2][1].size());
    $display("%0d", b[1][1][4]);
  end
endmodule
