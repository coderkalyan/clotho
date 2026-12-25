// 11.4.1, 11.3.4: the operation is 4-state, and only its result becomes 2-state: 1^x is x, then 0.
module top;
  bit [3:0] b;
  initial begin
    b = 4'b1111;
    b ^= 4'b0x0z;
    $display("b=%b", b);
  end
endmodule
