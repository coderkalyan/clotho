// In a string literal in macro text, a backslash and newline are both omitted
// (22.5.1).
`define TEXT "ab\
cd"
module t;
  initial $display(`TEXT);
endmodule
