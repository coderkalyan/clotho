// An external block is a constraint of its class, so a name in it refers to the class
// member before a variable outside the class (18.5, 18.5.1).
module t;
  int lim = 100;

  class C;
    rand bit [7:0] x;
    int lim = 200;
    extern constraint c;
  endclass

  constraint C::c { x == lim; }

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
