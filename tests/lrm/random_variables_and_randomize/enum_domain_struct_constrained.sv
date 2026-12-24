// 18.3, 18.4: excluding all named constants of a rand enum member of an unpacked
// structure leaves no solution.
typedef enum bit [2:0] {A = 3'd1, B = 3'd4} ab_e;
typedef struct { rand ab_e e; } us_t;

class C;
  rand us_t s;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with { s.e != A; };
    $display("not A: ok=%0d e=%0d", ok, p.s.e);
    ok = p.randomize() with { s.e != A; s.e != B; };
    $display("neither: ok=%0d", ok);
  end
endmodule
