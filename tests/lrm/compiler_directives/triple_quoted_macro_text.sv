// A newline in a triple-quoted string does not end the macro text (22.5.1).
`define TEXT """one
two""" // end of macro
module t;
  initial $display(`TEXT);
endmodule
