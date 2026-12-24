// A one-line comment in macro text ends before a backslash and newline, and the
// macro text continues on the next line (22.5.1).
`define SEVEN 1 // one \
  + 2 // two \
  + 4
module t;
  initial $display("%0d", `SEVEN);
endmodule
