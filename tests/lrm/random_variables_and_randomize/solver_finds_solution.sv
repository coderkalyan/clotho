// 18.3: if a solution exists the solver finds it. 221 = 13 * 17 has no other
// factoring with 1 < x < y, so one pair out of 2**32 is a solution.
class C;
  rand bit [15:0] x, y;
  constraint k { x * y == 221; x > 1; x < y; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("ok=%0d x=%0d y=%0d", ok, p.x, p.y);
  end
endmodule
