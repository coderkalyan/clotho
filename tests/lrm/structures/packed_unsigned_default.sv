// 7.2.1: a packed structure is unsigned by default, although every member
// here is signed.
module t;
  struct packed {
    byte a;
    byte b;
  } s;
  struct packed unsigned {
    byte a;
    byte b;
  } u;
  int i, j;

  initial begin
    s.a = -1;
    s.b = -1;
    i = s;
    u.a = -1;
    u.b = -1;
    j = u;
    $display("%0d %0d", i, s < 0);
    $display("%0d %0d", j, u < 0);
  end
endmodule
