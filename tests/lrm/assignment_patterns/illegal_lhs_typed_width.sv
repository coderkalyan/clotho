// 10.9: the right-hand side shall have as many bits as the typed pattern on the left; the vector is
// assignment compatible but has 16 bits, not 8.
module top;
  typedef logic [1:0][3:0] nibbles_t;
  logic [15:0] v = 16'h1234;
  logic [3:0] a, b;
  initial begin
    nibbles_t'{a, b} = v;
    $display("%h %h", a, b);
  end
endmodule
