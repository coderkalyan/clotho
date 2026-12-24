// 8.25: the generic class is part of what identifies a specialization, so classes of
// one name in two packages share nothing.
package p1;
  class C #(int N = 1);
    static int n = 0;
  endclass
endpackage

package p2;
  class C #(int N = 1);
    static int n = 0;
  endclass
endpackage

module t;
  initial begin
    p1::C#(4)::n = 5;
    $display("%0d %0d", p1::C#(4)::n, p2::C#(4)::n);
  end
endmodule
