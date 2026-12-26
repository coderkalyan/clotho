// constraint_mode(0) of the object turns off the constraint blocks of its class, but not
// the constraints of an inline block (18.3, 18.7, 18.9).
module t;
  class C;
    rand bit [15:0] x;
    constraint low { x < 8; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.constraint_mode(0);
    ret = c.randomize() with { x == 40000; };
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
