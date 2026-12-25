// 7.2, 7.2.1: a member has its own declared type, so its signedness is
// neither that of the structure nor that of a part-select.
module t;
  struct packed {
    byte      a;
    bit [7:0] b;
  } u;
  struct packed signed {
    byte      a;
    bit [7:0] b;
  } s;
  int i;

  initial begin
    u = 16'hFFFF;
    s = 16'hFFFF;
    i = u.a;
    $display("%0d", i);
    i = u.b;
    $display("%0d", i);
    i = s.a;
    $display("%0d", i);
    i = s.b;
    $display("%0d", i);
  end
endmodule
