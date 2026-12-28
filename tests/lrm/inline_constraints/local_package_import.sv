// local:: also finds a name that the scope of the call has from a wildcard import (18.7.1,
// 26.3).
package p;
  int lim = 200;
endpackage

module t;
  import p::*;

  class C;
    rand bit [15:0] x, y;
    int lim = 100;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == lim; y == local::lim; };
    $display("returned %0d: %0d %0d", ret, c.x, c.y);
  end
endmodule
