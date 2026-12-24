// 26.6: a named export may precede its import; the exported name is the original variable.
package p1;
  int x = 1;
endpackage

package p2;
  export p1::x;
  import p1::x;
endpackage

module top;
  import p2::x;
  initial begin
    x = 7;
    $display("p1::x %0d, p2::x %0d", p1::x, p2::x);
  end
endmodule
