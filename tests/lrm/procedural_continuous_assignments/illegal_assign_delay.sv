module top;
  logic v;
  initial begin
    assign #5 v = 1'b1;
  end
endmodule
