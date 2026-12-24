// An output port can be an expression with operators. It is not widened by a wider
// connection, and it follows its operands.
module m(output .sum(a + b));
  logic [3:0] a, b;
  initial begin
    a = 4'hf;
    b = 4'h1;
    #2;
    b = 4'h4;
  end
endmodule

module top;
  wire [7:0] sum;
  m u(.sum(sum));
  initial begin
    #1;
    $display("%h", sum);
    #2;
    $display("%h", sum);
  end
endmodule
