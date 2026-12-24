// 26.6 example p4: export p1::* covers a name imported by a later reference, not a local declaration.
package p1;
  int x = 1;
  int y = 2;
endpackage

package p4;
  import p1::*;
  export p1::*;
  int y = 20;
  function int get();
    return x;
  endfunction
endpackage

module top;
  import p4::*;
  initial begin
    p1::x = 5;
    $display("x %0d, get %0d, y %0d", x, get(), y);
  end
endmodule
