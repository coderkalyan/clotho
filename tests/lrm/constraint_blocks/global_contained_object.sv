// A rand object held by a rand property is solved with its container: the constraints of both hold
// in one call, and when they cannot both hold the call returns 0 and changes no variable (18.5.8).
// The inner lim is 200 at first: v == 200, and x == 5, so the call returns 1. With lim 300, v (8 bits)
// cannot equal 300, so the call returns 0 and v and x keep 9 and 77.
module t;
  class Inner;
    rand bit [7:0] v;
    int lim;
    constraint k { v == lim; }
  endclass

  class Outer;
    rand Inner i;
    rand bit [7:0] x;
    constraint k { x == 5; }
  endclass

  initial begin
    automatic Outer o = new;
    automatic int ok;
    o.i = new;
    o.i.lim = 200;
    ok = o.randomize();
    $display("%0d %0d %0d", ok, o.i.v, o.x);
    o.i.lim = 300;
    o.x = 77;
    o.i.v = 9;
    ok = o.randomize();
    $display("%0d %0d %0d", ok, o.i.v, o.x);
  end
endmodule
