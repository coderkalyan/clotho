// 7.2.1, Table 6-7: a packed structure with a 4-state member is a 4-state
// integral, so all of it starts at x; its 2-state member still reads 0.
module t;
  struct packed {
    bit   [1:0] b;
    logic [1:0] l;
  } s;

  initial $display("%b %b %b", s, s.b, s.l);
endmodule
