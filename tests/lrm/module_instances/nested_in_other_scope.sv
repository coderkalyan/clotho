// 23.4: a nested module that uses no outer names can be instantiated in the scopes inside
// the module around it, such as a generate block or another nested module.
module top;
  module show(input logic [7:0] a);
  endmodule
  if (1) begin : g
    show u(8'h11);
  end
  module sibling;
    show u(8'h22);
  endmodule
  initial begin
    #1;
    $display("generate block: %h", g.u.a);
    $display("nested module: %h", sibling.u.a);
  end
endmodule
