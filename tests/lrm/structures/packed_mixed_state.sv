// 7.2.1: one 4-state member makes the whole a 4-state vector. A 2-state
// member is converted to 2-state when read and back to 4-state when written.
module t;
  struct packed {
    bit   [3:0] b;
    logic [3:0] l;
  } s;

  initial begin
    s = 8'b1x0z_1x0z;
    $display("%b", s);
    $display("%b %b", s.b, s.l);
    s.b = 4'bx1z1;
    $display("%b", s);
  end
endmodule
