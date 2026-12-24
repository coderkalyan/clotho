// 26.3, 6.20.2: a package builds its own parameters and types from names it imports.
package p;
  parameter int W = 4;
  typedef logic [W-1:0] word_t;
endpackage

package q;
  import p::*;
  parameter int W2 = W * 2;
  typedef word_t [2:0] triple_t;
  function int scaled(int n);
    return n * W;
  endfunction
endpackage

module top;
  import q::*;
  triple_t t;
  logic [W2-1:0] v;
  initial begin
    $display("parameter %0d", W2);
    $display("type %0d", $bits(t));
    $display("range %0d", $bits(v));
    $display("function %0d", scaled(3));
  end
endmodule
