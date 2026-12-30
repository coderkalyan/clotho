// 10.4.2: an expression in the target of <= is evaluated when the statement executes, so the change of k before the
// update does not move the range.
module stream_with_nonblocking_position;
  bit [7:0] n;
  int       k;
  bit [7:0] f[0:3];

  initial begin
    n = 8'h01;
    k = 0;
    {>>{n, f with [k +: n]}} <= 24'h02_A1_A2;
    k = 1;
    $display("before update: n=%h f=%h %h %h %h", n, f[0], f[1], f[2], f[3]);
    #1;
    $display("after update: n=%h f=%h %h %h %h", n, f[0], f[1], f[2], f[3]);
  end
endmodule
