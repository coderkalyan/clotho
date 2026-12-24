// 18.7: inline constraints apply together with those of the class, and only to
// the call they are written on.
class C;
  rand bit [7:0] x;
  constraint k { x < 10; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize() with { x > 8; };
    $display("both ok=%0d x=%0d", ok, p.x);
    ok = p.randomize() with { x < 1; };
    $display("next call ok=%0d x=%0d", ok, p.x);
    ok = p.randomize() with { x > 9; };
    $display("contradiction ok=%0d x=%0d", ok, p.x);
  end
endmodule
