// Ruling on 10.4.2: a whole static queue can be written by a nonblocking assignment, from a stream or as its target.
module top;
  byte q [$], r [$];
  initial begin
    q <= {>>{16'h0102}};
    {>>{r}} <= 16'h0304;
    $display("before %0d %0d", q.size(), r.size());
    #1 $display("source %0d: %h %h", q.size(), q[0], q[1]);
    $display("target %0d: %h %h", r.size(), r[0], r[1]);
  end
endmodule
