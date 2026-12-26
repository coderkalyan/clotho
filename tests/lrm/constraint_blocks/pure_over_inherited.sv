// An abstract class can replace an inherited constraint by a pure one, which a derived
// class then implements (18.5.2).
module t;
  class A;
    rand bit [7:0] x;
    constraint c { x == 100; }
  endclass

  virtual class B extends A;
    pure constraint c;
  endclass

  class D extends B;
    constraint c { x == 200; }
  endclass

  D d;
  int ret;

  initial begin
    d = new;
    ret = d.randomize();
    $display("returned %0d: %0d", ret, d.x);
  end
endmodule
