// 8.12, 8.28: assigning a handle gives a second name to one object; assigning a
// structure copies it, though a handle inside still names the same object.
class C;
  int x;
endclass

module top;
  typedef struct { int n; C h; } s_t;
  s_t s1, s2;
  C p1, p2;
  initial begin
    p1 = new;
    p2 = p1;
    p2.x = 3;
    $display("class %0d %0d", p1.x, p2.x);
    p1 = null;
    $display("other name %0d", p2.x);
    s1.n = 1;
    s1.h = new;
    s2 = s1;
    s2.n = 2;
    s2.h.x = 7;
    $display("struct %0d %0d", s1.n, s2.n);
    $display("handle in struct %0d %0d", s1.h.x, s1.h == s2.h);
  end
endmodule
