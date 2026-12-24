module top;
  int a [4] = '{1, 2, 3, 4};
  int b [4] = '{9, 1, 2, 3};
  int c [4] = '{1, 2, 3, 5};
  int i, j;
  initial begin
    $display("constant %b %b", a[0:1] == b[1:2], a[0:1] != b[1:2]);
    i = 1;
    j = 2;
    $display("variable %b %b", a[i +: 2] == b[j +: 2], a[i +: 2] != b[j +: 2]);
    $display("last differs %b %b", a[2:3] == c[2:3], a[2:3] != c[2:3]);
    $display("last differs %b %b", a[j +: 2] == c[j +: 2], a[j +: 2] != c[j +: 2]);
  end
endmodule
