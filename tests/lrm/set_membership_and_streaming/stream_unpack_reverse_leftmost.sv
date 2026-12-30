// Ruling on 11.4.14.4: if no range of a << unpack gets its size from an operand before it, the leftmost bits that the
// operands need are taken and then reversed. Only the position comes from p, and z is unpacked after its range.
module stream_unpack_reverse_leftmost;
  bit [7:0] p, z;
  bit [7:0] f[0:3];
  bit [7:0] g[0:3];

  initial begin
    p = 8'h00;
    {<<8{p, f with [p +: 2]}} = 40'hA2_A1_01_44_55;
    $display("position: p=%h f=%h %h %h %h", p, f[0], f[1], f[2], f[3]);

    z = 8'h02;
    {<<8{g with [0 +: z], z}} = 32'h07_B2_B1_66;
    $display("later operand: z=%h g=%h %h %h %h", z, g[0], g[1], g[2], g[3]);
  end
endmodule
