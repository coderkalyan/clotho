// A call in a module uses the parameters and variables of its own instance (18.7, 23.10).
package p;
  class C;
    rand bit [15:0] x;
  endclass
endpackage

module user #(parameter int N = 1);
  p::C c;
  int lim = 10 * N;
  int ret;

  initial begin
    c = new;
    #N ret = c.randomize() with { x == lim + N; };
    $display("N=%0d: %0d, %0d", N, ret, c.x);
  end
endmodule

module t;
  user #(1) u1();
  user #(2) u2();
endmodule
