// Macro text is not joined with the text beside the usage, only `` joins tokens
// (22.5.1): this is 5 - - 1, not 5 -- 1.
`define MINUS -
module t;
  initial $display("%0d", 5 -`MINUS 1);
endmodule
