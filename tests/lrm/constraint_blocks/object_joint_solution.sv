// The variables of the container and of both contained objects are solved together. The only
// solution is found, whichever object comes first (18.3, 18.5.8).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { v <= 10; }
  endclass

  class Outer;
    rand Inner a, b;
    rand bit [3:0] x;
    constraint c { a.v + b.v + x == 6'd35; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.a = new;
    o.b = new;
    ret = o.randomize();
    $display("returned %0d: a.v=%0d b.v=%0d x=%0d", ret, o.a.v, o.b.v, o.x);
  end
endmodule
