// A derived constraint with the name of an inherited one replaces it. Objects of the base
// class keep theirs (18.5.2).
module t;
  class B;
    rand bit [7:0] x;
    constraint c { x == 100; }
  endclass

  class D extends B;
    constraint c { x == 200; }
  endclass

  B b;
  D d;
  int ret;

  initial begin
    b = new;
    d = new;
    ret = d.randomize();
    $display("derived returned %0d: %0d", ret, d.x);
    ret = b.randomize();
    $display("base returned %0d: %0d", ret, b.x);
  end
endmodule
