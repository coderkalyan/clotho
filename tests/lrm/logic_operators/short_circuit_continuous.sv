// 10.3.2, 11.3.5: a continuous assignment follows an operand that was skipped when
// it was first evaluated.
module t;
  logic a = 1'b0, b = 1'b0;
  wire y = a && b;
  initial begin
    #1 b = 1'b1;
    #1 $display("b rises: %b", y);
    a = 1'b1;
    #1 $display("a rises: %b", y);
    b = 1'b0;
    #1 $display("b falls: %b", y);
  end
endmodule
