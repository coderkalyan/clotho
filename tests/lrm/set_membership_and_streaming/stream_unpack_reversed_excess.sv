// 11.4.14.3: with << too, the bits consumed are the left-most ones of the source expression.
module top;
  logic [31:0] a;
  initial begin
    {<<byte{a}} = 40'h1122334455;
    $display("%h", a);
  end
endmodule
