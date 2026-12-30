// 11.4.14.3, 11.4.14.4: a range sees the value that the operand gets. The x bit becomes 0 in the 2-state n, and
// 4'hE is -2 in the signed s.
module stream_unpack_operand_type;
  bit [7:0]        n;
  bit signed [3:0] s;
  bit [7:0]        f[0:3];
  bit [7:0]        g[0:3];

  initial begin
    n = 8'h01;
    {>>{n, f with [0 +: n]}} = {8'b0000_0x10, 8'hA1, 8'hA2};
    $display("n=%h f=%h %h %h %h", n, f[0], f[1], f[2], f[3]);

    s = -4;
    {>>{s, g with [s + 4]}} = 12'hE_B1;
    $display("s=%0d g=%h %h %h %h", s, g[0], g[1], g[2], g[3]);
  end
endmodule
