// 11.4.11, Table 7-1: with an ambiguous condition, unpacked arrays are combined by
// element. A 4-state element that differs becomes all x, a 2-state one 0.
module t;
  logic zero = 1'b0, cx = 1'bx;
  logic [3:0] a[3] = '{4'b0001, 4'b0101, 4'b0011};
  logic [3:0] b[3] = '{4'b0001, 4'b0111, 4'b0011};
  logic [3:0] r[3];
  int p[2] = '{1, 2}, q[2] = '{1, 3}, s[2];
  initial begin
    r = zero ? a : b;
    $display("0, logic: %b %b %b", r[0], r[1], r[2]);
    r = cx ? a : b;
    $display("x, logic: %b %b %b", r[0], r[1], r[2]);
    s = cx ? p : q;
    $display("x, int: %0d %0d", s[0], s[1]);
  end
endmodule
