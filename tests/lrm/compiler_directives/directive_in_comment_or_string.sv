// Directives are not recognized in comments or string literals (22.2).
`define A 1
// `define A 2
/* `undef A
`define A 3 */
module t;
  initial begin
    $display("`undef A");
`ifdef A
    $display("%0d", `A);
`endif
  end
endmodule
