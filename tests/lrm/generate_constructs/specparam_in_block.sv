// 27.2: a generate block may not contain a specparam declaration.
module top;
  if (1) begin : g specparam D = 3; end
endmodule
