// The first argument of $sformat is a variable to assign, so it cannot be a constant.
module sformat_to_parameter;
  localparam string P = "old";
  initial $sformat(P, "%0d", 12);
endmodule
