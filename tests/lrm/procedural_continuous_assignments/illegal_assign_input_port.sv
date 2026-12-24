module child (input var logic p);
  initial begin
    assign p = 1'b1;
  end
endmodule
module top;
  logic x = 1'b0;
  child u (.p(x));
endmodule
