// 16.9.3: a local variable is not allowed in the operand of a sampled value
// function, also when it is only part of the operand expression.
module local_variable_operand;
  bit clk = 0;
  logic [3:0] d = 4'd0;

  property p;
    logic [3:0] v;
    @(posedge clk) (1'b1, v = d) ##1
      ($past(v + d) == 4'd0);
  endproperty

  cover property (p);

  initial #5 clk = 1;
endmodule
