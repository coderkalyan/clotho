// 10.9: a typed pattern of a packed type on the left takes a vector of the same number of bits.
module top;
  typedef logic [1:0][3:0] nibbles_t;
  logic [7:0] v = 8'h12;
  logic [3:0] a, b;
  initial begin
    nibbles_t'{a, b} = v;
    $display("a=%h b=%h", a, b);
  end
endmodule
