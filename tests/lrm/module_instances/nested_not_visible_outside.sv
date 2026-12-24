// 23.4: a nested module is local to the module around it.
module part;
  module inner(input logic a);
  endmodule
  inner u(1'b1);
endmodule

module top;
  part p();
  inner v(1'b1);
endmodule
