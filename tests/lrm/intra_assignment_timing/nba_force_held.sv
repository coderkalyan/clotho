// 10.6.2: a force holds the variable it names, so a timed or nonblocking update of it is
// dropped. The strings and queues written by the same statement are written.
module top;
  logic [7:0] v = 8'h00, w = 8'h00, x = 8'h00, y = 8'h00;
  string s, t;
  byte q [$];

  initial begin
    force v = 8'hAA;
    force x = 8'hBB;
    {>>{v, s}} <= 24'h114142;
    {>>{w, q}} <= #2 24'h224344;
    #1 $display("%h [%s]", v, s);
    #2 $display("%h %h %h", w, q[0], q[1]);
    {>>{x, t}} = #1 24'h334546;
    $display("%h [%s]", x, t);
    s = "";
    q = {};
    {>>{y, s}} <= #5 24'h444748;
    #1 force y = 8'hCC;
    #5 $display("%h [%s]", y, s);
    release v;
    release x;
    release y;
    {>>{v, s}} <= #1 24'h55494A;
    #2 $display("%h [%s]", v, s);
  end
endmodule
