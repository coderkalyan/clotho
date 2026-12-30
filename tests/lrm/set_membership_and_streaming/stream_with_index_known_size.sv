// Ruling on 11.4.14.4: [i] has one element, so its size is known even if i comes from the stream.
module top;
  byte i;
  byte q [$];
  byte f [0:3];
  initial begin
    {>>{q, i, f with [i]}} = 32'h11_12_02_A1;
    $display("rest: q %0d: %h %h i %h f %h %h %h %h", q.size(), q[0], q[1], i, f[0], f[1], f[2], f[3]);
    f = '{default: 0};
    i = 0;
    {<<8{i, f with [i]}} = 32'hB1_01_44_55;
    $display("reversed: i %h f %h %h %h %h", i, f[0], f[1], f[2], f[3]);
  end
endmodule
