// 18.3, 18.8: an enum used as state may hold a value outside its named
// constants without making the constraints fail. An inactive enum is state too.
typedef enum bit [2:0] {A = 3'd1, B = 3'd4} ab_e;

class C;
  ab_e st;
  rand ab_e e;
  rand bit [2:0] x, y;
  constraint k { x == st; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.st = ab_e'(3'd2);
    ok = p.randomize();
    $display("nonrandom: ok=%0d x=%0d st=%0d", ok, p.x, p.st);
    p.e = ab_e'(3'd3);
    p.e.rand_mode(0);
    ok = p.randomize() with { y == e; };
    $display("inactive: ok=%0d y=%0d e=%0d", ok, p.y, p.e);
  end
endmodule
