// 10.7: the size of the left-hand side is part of the context in which the
// right-hand side is evaluated.
module top;
  logic [7:0] a, b, narrow, sum;
  logic [8:0] wide;
  logic       carry;
  initial begin
    a = 8'hff;
    b = 8'h01;
    wide = a + b;
    narrow = (a + b) >> 1;
    {carry, sum} = a + b;
    $display("9 bits %h", wide);
    $display("8 bits %h", narrow);
    $display("concatenation %b %h", carry, sum);
  end
endmodule
