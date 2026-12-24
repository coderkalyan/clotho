module top;
  logic v;
  task automatic t(input logic x);
    assign v = x;
  endtask
  initial t(1'b1);
endmodule
