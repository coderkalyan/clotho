// randomize() is virtual: through a base class handle it uses the constraints of the
// object (18.5.2).
module t;
  class B;
    rand bit [7:0] x;
  endclass

  class D extends B;
    constraint c { x == 200; }
  endclass

  B b;
  D d;
  int ret;

  initial begin
    d = new;
    b = d;
    ret = b.randomize();
    $display("returned %0d: %0d", ret, b.x);
  end
endmodule
