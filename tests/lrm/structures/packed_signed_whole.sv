// 7.2.1: the signedness of a packed structure decides how the whole behaves
// in operators, although every member here is unsigned.
module t;
  struct packed signed {
    bit [3:0] hi;
    bit [3:0] lo;
  } s;
  int i;

  initial begin
    s.hi = 4'hF;
    s.lo = 4'h6;
    i = s;
    $display("%0d", i);
    $display("%0d", s);
    $display("%0d", s < 0);
    $display("%0d", s / 2);
  end
endmodule
