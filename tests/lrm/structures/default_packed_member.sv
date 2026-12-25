// 7.2.2, 7.2.1: only the members of a packed structure cannot have default
// values; a packed structure that is a member of an unpacked one can. Its
// fields are written one at a time.
module t;
  typedef struct packed {
    logic [3:0] h;
    logic [3:0] l;
  } p_t;
  struct {
    p_t p = 8'hA5;
    p_t q;
  } s;

  initial begin
    $display("default %h %h %b", s.p.h, s.p.l, s.q);
    s.p.l = 4'h3;
    s.q.h = 4'hC;
    $display("fields written %h %b", s.p, s.q);
  end
endmodule
