// Ruling on 11.4.14.4: a range with a constant number of elements has a known size, even if its position comes from
// the stream. The string takes the bits left after two elements, and its first character gives the position.
module stream_unpack_rest_constant_size;
  string    s;
  bit [7:0] f[0:3];

  initial begin
    s = "0";
    {>>{s, f with [s[0] - 8'h30 +: 2]}} = 40'h32_58_59_A1_A2;
    $display("s=%s f=%h %h %h %h", s, f[0], f[1], f[2], f[3]);
  end
endmodule
