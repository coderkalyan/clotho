// 11.4.5, 11.4.11, 7.6, by a ruling: == and the merge of ?: pair the elements of two
// arrays from left to right, not by index.
module t;
  int a[0:2] = '{1, 2, 3};
  int b[2:0] = '{1, 2, 3};
  int c[2:0] = '{1, 2, 4};
  int r[0:2];
  logic cx = 1'bx;
  initial begin
    $display("==: %b", a == b);
    r = cx ? a : c;
    $display("x ? 1 2 3 : 1 2 4: %0d %0d %0d", r[0], r[1], r[2]);
  end
endmodule
