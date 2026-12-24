// 23.11, 27.3: a bind directive in a generate block takes effect only if the block is
// instantiated.
module tgt;
endmodule

module mon #(parameter int N = 0);
  initial #1 $display("bind %0d applies", N);
endmodule

module top;
  tgt a();
  if (1) begin : selected
    bind tgt mon #(1) chk1();
  end else begin : unselected
    bind tgt mon #(2) chk2();
  end
endmodule
