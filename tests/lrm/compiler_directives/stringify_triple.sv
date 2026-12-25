// Between two `""" an actual argument is substituted, and a backslash and
// newline leave the newline in the string (22.5.1).
`define LINES(VAL) `"""line1\
line2 - VAL`"""
module t;
  initial $display(`LINES(FOO));
endmodule
