// 10.9: a pattern on the left takes the members of the structure, or the elements of the array,
// on the right in order. The right side is read before any member is written (10.4.1), and it
// may be any expression of the type, also a function call (13.4.1) or a pattern.
module top;
  typedef struct { int x; int y; } point_t;
  typedef struct { point_t p; point_t q; } line_t;
  typedef int pair_t [2];
  point_t s = '{3, 4};
  line_t l = '{'{1, 2}, '{3, 4}};
  int v, w;

  function automatic point_t make(int n);
    return '{n, n + 1};
  endfunction

  initial begin
    '{s.y, s.x} = s;
    $display("own members: %0d %0d", s.x, s.y);
    '{l.q, l.p} = l;
    $display("own parts: %0d %0d %0d %0d", l.p.x, l.p.y, l.q.x, l.q.y);
    '{v, w} = make(5);
    $display("call: %0d %0d", v, w);
    '{v, w} = pair_t'{8, 9};
    $display("pattern: %0d %0d", v, w);
    '{s.y, s.x} <= s;
    #1 $display("nonblocking: %0d %0d", s.x, s.y);
  end
endmodule
