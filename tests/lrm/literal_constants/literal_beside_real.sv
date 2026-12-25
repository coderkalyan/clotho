// 11.8.2, 5.7.1, 5.9: beside a real operand a literal is self-determined and then
// converted, so '1 is one bit and "A" is 65.
module t;
  initial begin
    $display("unbased %f", 1.5 + '1);
    $display("string %f", "A" + 0.5);
  end
endmodule
