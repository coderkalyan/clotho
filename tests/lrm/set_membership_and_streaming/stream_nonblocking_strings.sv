// 10.4.2, 11.4.14: a nonblocking assignment to a stream computes the value of every operand when
// the statement executes, a string or a queue included, and writes each one later. A stream is
// also a source of a nonblocking assignment to a string or an array.
module top;
  logic clk = 0;
  byte n;
  string s, t, u;
  byte q [$], r [$], d [];
  byte arr [2], picked [4] = '{default: 0};
  struct {
    string name;
    byte data [$];
  } rec;
  string names [2];
  byte src [$] = '{8'h41, 8'h42};

  initial begin
    {>>{s, q}} <= "AB";
    {>>{n, d}} <= #2 24'h112233;
    {<<8{u, names}} <= #2 {>>{src}};
    {>>{rec}} <= @(posedge clk) 16'h4344;
    t <= #2 {>>{src, src}};
    r <= #2 {<<8{16'h0102}};
    arr <= #2 {>>{src}};
    src = '{8'h7a};
    $display("%0d %0d %0d", s.len(), q.size(), d.size());
    #1 $display("%s %0d", s, q.size());
    $display("%h %0d %s", n, d.size(), t);
    #2 $display("%h %p %s %p %p %h %h", n, d, t, r, names, arr[0], arr[1]);
    $display("%s %0d", u, rec.data.size());
    clk = 1;
    #1 $display("%s %p", rec.name, rec.data.size());
    {>>{n, picked with [n +: 2]}} <= #1 24'h015566;
    #2 $display("%h %h %h %h %h", n, picked[0], picked[1], picked[2], picked[3]);
  end
endmodule
