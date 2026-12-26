// A pure constraint is implemented by a block or by a prototype with an external block, by
// any class below it. A further derived class inherits the implementation (18.5.2).
module t;
  virtual class A;
    rand bit [7:0] x;
    pure constraint c;
  endclass

  virtual class StillAbstract extends A;
  endclass

  class Block extends StillAbstract;
    constraint c { x == 100; }
  endclass

  class External extends StillAbstract;
    extern constraint c;
  endclass

  constraint External::c { x == 150; }

  class Inherits extends Block;
  endclass

  Block b;
  External e;
  Inherits i;
  int ret;

  initial begin
    b = new;
    e = new;
    i = new;
    ret = b.randomize();
    $display("block returned %0d: %0d", ret, b.x);
    ret = e.randomize();
    $display("external returned %0d: %0d", ret, e.x);
    ret = i.randomize();
    $display("inherited returned %0d: %0d", ret, i.x);
  end
endmodule
