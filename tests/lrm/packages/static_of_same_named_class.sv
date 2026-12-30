// 26.3, 8.9: classes of one name in two packages have static properties of their own, whichever
// package reaches them first.
package p;
  class c;
    static int x = 11;
  endclass
endpackage

package q;
  class c;
    static int x = 22;
  endclass
  int sum = p::c::x + c::x;
endpackage

module top;
  initial begin
    p::c::x++;
    $display("%0d %0d %0d", q::sum, p::c::x, q::c::x);
  end
endmodule
