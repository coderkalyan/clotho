// 13.4.3: a constant function may use the parameters of its module, with the
// values of the instance, and those of a package.
package p;
  localparam int K = 5;
endpackage

module sub #(parameter int N = 1);
  function int f();
    return N * 10 + p::K;
  endfunction

  localparam int P = f();
endmodule

module top;
  sub a();
  sub #(3) b();

  initial $display("%0d %0d", a.P, b.P);
endmodule
