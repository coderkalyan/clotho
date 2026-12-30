// Ruling on 11.4.14.4: a built-in method called in a range is a read by the range itself, so it sees the new value.
// The old size of q and the old length of s are 1.
module top;
  byte q [$];
  string s;
  byte f [0:3];
  initial begin
    q = '{8'h09};
    {>>{q with [0 +: 3], f with [0 +: q.size()]}} = 48'h11_12_13_A1_A2_A3;
    $display("size: q %0d: %h %h %h f %h %h %h %h", q.size(), q[0], q[1], q[2], f[0], f[1], f[2], f[3]);
    f = '{default: 0};
    s = "Z";
    {>>{s, f with [s.len() +: 1]}} = 24'h58_59_B1;
    $display("len: s %s f %h %h %h %h", s, f[0], f[1], f[2], f[3]);
  end
endmodule
