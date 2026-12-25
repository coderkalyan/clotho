// A macro expression has only identifiers, logical operators and parentheses, no
// numbers (22.6).
module t;
  `ifdef (A || 1) initial $display("yes"); `endif
endmodule
