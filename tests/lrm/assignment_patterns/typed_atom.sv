// 10.9, Syntax 10-5: an integer atom type can prefix a pattern, whose value then has its sign.
module top;
  initial $display("%0d", byte'{7:1, 0:1, default:0});
endmodule
