// 7.5: dynamic arrays of one-bit variables: the legal counterpart of illegal_net and
// illegal_packed_dimension.
module test;
  bit p[];
  logic w[];
  initial begin
    p = new[2];
    p[1] = 1'b1;
    w = new[2];
    w[0] = 1'b1;
    $display("%b %b", p[0], p[1]);
    $display("%b %b", w[0], w[1]);
  end
endmodule
