// 18.8: the value of an inactive variable takes part in the constraints as state.
class C;
  rand bit [7:0] x, y;
  constraint lt { x < y; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.y.rand_mode(0);
    p.x = 9;
    p.y = 1;
    ok = p.randomize();
    $display("y is 1: ok=%0d x=%0d y=%0d", ok, p.x, p.y);
    p.x = 9;
    p.y = 0;
    ok = p.randomize();
    $display("y is 0: ok=%0d x=%0d y=%0d", ok, p.x, p.y);
  end
endmodule
