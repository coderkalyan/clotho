// 11.4.11, 6.16, Table 7-1: string arms, one of them possibly a literal. With an
// ambiguous condition the result is the common value, or "" if they differ.
module t;
  logic one = 1'b1, zero = 1'b0, cx = 1'bx;
  string a = "left", b = "right", same = "left";
  string r;
  initial begin
    r = one ? a : b;
    $display("1 left right: [%s]", r);
    r = zero ? a : "literal";
    $display("0 left literal: [%s]", r);
    r = cx ? a : same;
    $display("x left left: [%s]", r);
    r = cx ? a : b;
    $display("x left right: [%s] length %0d", r, r.len());
  end
endmodule
