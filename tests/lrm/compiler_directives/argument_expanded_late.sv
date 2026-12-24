// A macro usage in an actual argument is expanded only after substitution into
// the outer text (22.5.1). There it follows the new definition of K.
`define K 1
`define CHANGE_THEN_SHOW(x) \
  `define K 2 \
  $display("%0d", x);
module t;
  initial begin
    `CHANGE_THEN_SHOW(`K)
  end
endmodule
