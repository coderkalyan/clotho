// Ruling on 11.4.14.4: each range is evaluated once, also if its size decides how many bits q takes.
// i is not an operand, so it keeps every increment.
module stream_unpack_range_once;
  int       i;
  bit [7:0] q[$];
  bit [7:0] f[0:3];
  bit [7:0] g[0:3];

  initial begin
    i = 0;
    {>>{f with [i++], g with [i++]}} = 16'hA1_A2;
    $display("two ranges: i=%0d f=%h %h %h %h g=%h %h %h %h", i,
             f[0], f[1], f[2], f[3], g[0], g[1], g[2], g[3]);

    f = '{default: 8'h00};
    i = 2;
    {>>{q, f with [0 +: i++]}} = 32'h11_12_C1_C2;
    $display("after a queue: i=%0d q: size=%0d %h %h f=%h %h %h %h", i,
             q.size(), q[0], q[1], f[0], f[1], f[2], f[3]);
  end
endmodule
