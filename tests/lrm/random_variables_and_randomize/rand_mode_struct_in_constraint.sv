// 18.8: an inactive member of an unpacked structure is state for the
// constraints, while the other member is solved.
typedef struct {
  rand bit [7:0] a;
  rand bit [7:0] b;
} pair_t;

class C;
  rand pair_t s;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.s.a = 77;
    p.s.a.rand_mode(0);
    ok = p.randomize() with { s.b == s.a + 1; };
    $display("other: ok=%0d a=%0d b=%0d", ok, p.s.a, p.s.b);
    ok = p.randomize() with { s.a == 6; };
    $display("inactive one: ok=%0d a=%0d", ok, p.s.a);
  end
endmodule
