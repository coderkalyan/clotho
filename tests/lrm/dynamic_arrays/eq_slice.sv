// 7.4.6: slices of dynamic arrays compare by the selected elements only.
module test;
  int a[];
  int b[];
  int i;
  initial begin
    a = new[3];
    b = new[3];
    a[0] = 1;
    a[1] = 2;
    a[2] = 3;
    b[0] = 2;
    b[1] = 3;
    b[2] = 9;
    i = 1;
    $display("%b %b", a[i +: 2] == b[0:1], a[i +: 2] != b[0:1]);
    $display("%b %b", a[0:1] == b[0:1], a[0:1] != b[0:1]);
  end
endmodule
