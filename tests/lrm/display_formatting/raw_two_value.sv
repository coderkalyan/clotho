// %u writes the bits in 32-bit words, the word with the LSB first, and takes
// x and z bits as 0. Each word reads the same in either byte order.
module top;
  logic [95:0] v;
  initial begin
    v = 96'h45464645_43444443_41424241;
    v[5] = 1'bx;
    v[13] = 1'bz;
    $display("%u", v);
    $display("%U", v[31:0]);
  end
endmodule
