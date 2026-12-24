// A condition with an operator shall be in parentheses (22.6).
module t;
  `ifdef !A initial $display("not A"); `endif
endmodule
