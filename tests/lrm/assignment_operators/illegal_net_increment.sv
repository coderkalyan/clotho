// 6.5, 11.4.2: ++ is a procedural assignment, which a net does not allow.
module top;
  wire [7:0] w;
  const int k = 5;
  int a, b, v;
  assign w = 8'd1;
  initial begin
    a = 1;
    b = 2;
    w++;
    a += 1;
    #1 $display("w=%0d k=%0d v=%0d a=%0d b=%0d", w, k, v, a, b);
  end
endmodule
