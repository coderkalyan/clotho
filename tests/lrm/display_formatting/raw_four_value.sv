// %z writes one s_vpi_vecval structure (aval, then bval) for each 32 bits, the
// one with the LSB first, with ab = 00, 10, 11, 01 for 0, 1, x, z.
//   0xz0_0z1x: aval 0100_0011 "C", bval 0110_0101 "e"
//   0xz0_00z1: aval 0100_0001 "A", bval 0110_0010 "b"
// All bytes of a word are equal, so the byte order does not matter.
module top;
  logic [63:0] v = {{4{8'b0xz0_00z1}}, {4{8'b0xz0_0z1x}}};
  initial begin
    $display("%z", v);
    $display("%Z", v[63:32]);
  end
endmodule
