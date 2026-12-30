// 11.4.14.1, 11.4.14.3, 7.10.5: arrays of 1-, 2- and 4-bit elements in a stream, and a range that
// ends within and past the bound of a queue.
module top;
  bit          flags [] = '{1, 0, 1, 1, 0, 0, 1, 0, 1, 1};
  logic [1:0]  two [3] = '{2'b1z, 2'bx0, 2'b01};
  logic [3:0]  nib [$];
  bit          many [];
  byte         q [$];
  byte         bounded [$:3] = '{1, 2, 3};
  logic [5:0]  six;
  logic [99:0] back;
  initial begin
    q = {>>{flags}};
    $display("flags %0d %h %h", q.size(), q[0], q[1]);
    six = {>>{two}};
    $display("pairs %b", six);
    {>>{two}} = 6'b01x1z0;
    $display("pairs %b %b %b", two[0], two[1], two[2]);
    nib = {>>{16'h1x2z}};
    $display("nibbles %0d %h %h %h %h", nib.size(), nib[0], nib[1], nib[2], nib[3]);
    many = {>>{ {25{4'hb}} }};
    back = {>>{many}};
    $display("many %0d %h", many.size(), back);
    {>>{bounded with [1 +: 2]}} = 16'h0a0b;
    $display("bounded %0d %h %h %h", bounded.size(), bounded[0], bounded[1], bounded[2]);
    {>>{bounded with [3 +: 2]}} = 16'h0c0d;
    $display("bounded %0d %h %h %h %h", bounded.size(), bounded[0], bounded[1], bounded[2], bounded[3]);
  end
endmodule
