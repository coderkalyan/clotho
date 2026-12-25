// 7.2.1: a packed structure inside a packed structure occupies its place in
// the vector, and its members are reached through it.
module t;
  typedef struct packed {
    logic [3:0] x;
    logic [3:0] y;
  } in_t;
  struct packed {
    logic [3:0] head;
    in_t        p;
    in_t        q;
  } s;

  initial begin
    s = 20'hABCDE;
    $display("%h %h %h", s.head, s.p, s.q);
    $display("%h %h %h %h", s.p.x, s.p.y, s.q.x, s.q.y);
    s.q.x = 4'h1;
    s.p = 8'h23;
    $display("%h", s);
  end
endmodule
