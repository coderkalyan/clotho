// 10.8, 10.3.2, 9.2.2.2.1: a continuous assignment and always_comb follow every operand of a
// pattern: nested, positional or keyed, and default.
module top;
  typedef struct { struct { logic [7:0] x; logic [7:0] y; } p; logic [7:0] z; } s_t;
  logic [7:0] a = 1, b = 2, c = 3;
  s_t s, t;
  assign s = '{p:'{a, b}, default:c};
  always_comb t = '{p:'{a, b}, default:c};
  initial begin
    #1 $display("assign: %0d %0d %0d comb: %0d %0d %0d", s.p.x, s.p.y, s.z, t.p.x, t.p.y, t.z);
    b = 5;
    #1 $display("assign: %0d %0d %0d comb: %0d %0d %0d", s.p.x, s.p.y, s.z, t.p.x, t.p.y, t.z);
    c = 6;
    #1 $display("assign: %0d %0d %0d comb: %0d %0d %0d", s.p.x, s.p.y, s.z, t.p.x, t.p.y, t.z);
    a = 4;
    #1 $display("assign: %0d %0d %0d comb: %0d %0d %0d", s.p.x, s.p.y, s.z, t.p.x, t.p.y, t.z);
  end
endmodule
