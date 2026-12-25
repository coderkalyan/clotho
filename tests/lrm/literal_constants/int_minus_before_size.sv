// 5.7.1, 11.4.3.1: a minus before the size is a unary operator on the finished
// literal. The literal is first extended to the size of the expression.
module t;
  logic [15:0] v;
  initial begin
    $display("8 bits %0d", -8'd6);
    v = -8'd250;
    $display("16 bits %h", v);
  end
endmodule
