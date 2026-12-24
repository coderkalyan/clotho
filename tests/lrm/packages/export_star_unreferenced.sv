// 26.6: export p1::* leaves out a candidate that the package did not import.
package p1;
  int x = 1;
  int y = 2;
endpackage

package p4;
  import p1::*;
  export p1::*;
  function int get();
    return x;
  endfunction
endpackage

module top;
  import p4::*;
  initial $display("y %0d", y);
endmodule
