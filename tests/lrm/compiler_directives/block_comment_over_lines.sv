// A newline in a block comment does not end the macro text and needs no
// backslash (22.5.1).
`define THREE 1 /* one
  and */ + 2
module t;
  initial $display("%0d", `THREE);
endmodule
