// 7.2.1: a packed structure whose members are all 2-state is a 2-state
// vector: it starts at 0 and keeps no x or z.
module t;
  struct packed {
    bit [3:0] a;
    byte      b;
  } s;

  initial begin
    $display("%b", s);
    s = 12'b1x0z_1111_zx01;
    $display("%b", s);
  end
endmodule
