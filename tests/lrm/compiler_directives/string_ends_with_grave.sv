// A string that starts with " and is followed by `" has ` as its last character
// and ends at that " (22.5.1).
`define TEXT "abc`"
module t;
  initial $display(`TEXT);
endmodule
