// 18.3: under constraints too an enum variable gets only named constants, so
// excluding all of them leaves no solution.
typedef enum bit [2:0] {A = 3'd1, B = 3'd4} ab_e;

class C;
  rand ab_e e;
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with { e != A; };
    $display("not A: ok=%0d e=%0d", ok, p.e);
    ok = p.randomize() with { e != A; e != B; };
    $display("neither: ok=%0d", ok);
  end
endmodule
