// 26.3: p2::x names a declaration made in p2; importing x does not declare it there.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::x;
  function int get();
    return x;
  endfunction
endpackage

module top;
  initial $display("x %0d", p2::x);
endmodule
