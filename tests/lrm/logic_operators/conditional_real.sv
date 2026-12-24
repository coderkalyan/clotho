// 11.3.1, 11.4.11: one real arm makes the result real whichever arm is selected;
// a real condition does not.
module t;
  logic one = 1'b1, zero = 1'b0;
  int i7 = 7, i2 = 2;
  real r = 2.5;
  real result;
  initial begin
    result = (one ? i7 : r) / 2;
    $display("int arm selected, other real: %0.2f", result);
    result = (zero ? i7 : r) / 2;
    $display("real arm selected: %0.2f", result);
    result = (r ? i7 : i2) / 2;
    $display("only the condition real: %0.2f", result);
  end
endmodule
