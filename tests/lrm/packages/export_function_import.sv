// 26.6, 26.3: export p1::* does not cover an import that belongs to a function of the package.
package p1;
  int x = 1;
endpackage

package p2;
  export p1::*;
  function int get();
    import p1::x;
    return x;
  endfunction
endpackage

module top;
  import p2::*;
  initial $display("x %0d", x);
endmodule
