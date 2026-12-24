// In a generate loop each copy of the assignment drives its own bit of one variable.
module top;
  logic [3:0] a, v;
  for (genvar i = 0; i < 4; i++) begin : g
    assign v[i] = a[3 - i];
  end
  initial begin
    a = 4'b0011;
    #1 $display("v=%b", v);
    a = 4'b0010;
    #1 $display("v=%b", v);
  end
endmodule
