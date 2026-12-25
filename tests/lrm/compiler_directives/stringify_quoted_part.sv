// Between two `""", a " starts a string literal, in which nothing is substituted
// (22.5.1).
`define TEXT(h) `"""h "h" h`"""
module t;
  initial $display(`TEXT(one));
endmodule
