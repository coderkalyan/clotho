// 11.2.2, 6.22.2: the operands need equivalent types, not matching ones: elements of
// type byte and of type bit signed [0:7] are equivalent.
module test;
  byte a[];
  bit signed [0:7] b[];
  initial begin
    a = new[1];
    b = new[1];
    a[0] = 8'h0f;
    b[0] = 8'h0f;
    $display("%b", a == b);
    b[0] = 8'hf0;
    $display("%b", a == b);
  end
endmodule
