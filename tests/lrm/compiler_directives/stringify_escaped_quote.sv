// `\`" puts the escape sequence \" in the expansion (22.5.1).
`define msg(x,y) `"x: `\`"y`\`"`"
module t;
  initial $display(`msg(left side,right side));
endmodule
