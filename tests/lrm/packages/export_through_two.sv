// 26.6 example p3: export p2::* passes on a name that p2 itself exports from p1.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::x;
  export p1::*;
endpackage

package p3;
  import p1::*;
  import p2::*;
  export p2::*;
  function int get();
    return x;
  endfunction
endpackage

module top;
  import p3::*;
  initial $display("x %0d", x);
endmodule
