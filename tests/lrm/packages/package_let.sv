// 11.12, 26.2: a let of a package binds its free names in the package, not where it is used.
package p;
  int bias = 10;
  let biased(a) = a + bias;
endpackage

module top;
  import p::biased;
  int bias = 1;
  initial begin
    $display("qualified %0d", p::biased(5));
    $display("imported %0d", biased(6));
  end
endmodule
