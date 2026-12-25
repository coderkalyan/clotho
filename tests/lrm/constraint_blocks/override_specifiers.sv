// :initial, :extends and :final are accepted where they hold, alone and combined, on
// blocks, on overrides of pure constraints, and on both parts of an external constraint
// (18.5.2).
module t;
  virtual class A;
    rand bit [7:0] x, y, z;
    pure constraint p;
  endclass

  class B extends A;
    constraint :extends p { x == 101; }
    constraint :initial :final q { y == 102; }
    extern constraint :initial r;
  endclass

  constraint :initial B::r { z == 103; }

  class D extends B;
    constraint :extends :final p { x == 201; }
    extern constraint :extends r;
  endclass

  constraint :extends D::r { z == 203; }

  B b;
  D d;
  int ret;

  initial begin
    b = new;
    d = new;
    ret = b.randomize();
    $display("base returned %0d: %0d %0d %0d", ret, b.x, b.y, b.z);
    ret = d.randomize();
    $display("derived returned %0d: %0d %0d %0d", ret, d.x, d.y, d.z);
  end
endmodule
