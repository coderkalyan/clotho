// 6.20.6, 11.4.2: ++ writes its operand, which a const does not allow.
module top;
  wire [7:0] w;
  const int k = 5;
  int a, b, v;
  assign w = 8'd1;
  initial begin
    a = 1;
    b = 2;
    k++;
    a += 1;
    #1 $display("w=%0d k=%0d v=%0d a=%0d b=%0d", w, k, v, a, b);
  end
endmodule
