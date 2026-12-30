// 7.10.1: a slice of a queue as an operand of a target takes the elements in it, first cut to the queue: "Q[a:b] where
// a < 0 is the same as Q[0:b]", "where b > $ is the same as Q[a:$]", and it is empty for a > b or an unknown bound. The
// queue keeps its size.
module top;
  byte q [$], s [$] = '{7, 8}, a [$], n;
  int i = 1;
  logic [3:0] x = 'x;
  string words [$] = '{"a", "b", "c"};
  task automatic show(string name);
    $display("%s: q %p n %0d a %p", name, q, n, a);
    q = '{1, 2, 3, 4};
    n = 0;
    a = {};
  endtask
  initial begin
    q = '{1, 2, 3, 4};
    {>>{q[1:2]}} = 16'h0708;
    show("constant");
    {>>{q[i:i+1]}} = s;
    show("from a queue");
    {>>{n, q[i +: 2]}} = 24'h050708;
    show("indexed");
    {<<8{n, q[$-1:$]}} = 24'h080705;
    show("last");
    {>>{q[-1:0], n}} = 16'h0705;
    show("cut at the start");
    {>>{q[3:9], n}} = 16'h0705;
    show("cut at the end");
    {>>{q[3:1], q[x:1], q[7:9], n}} = 8'h05;
    show("empty");
    {>>{a, q[1:2], n}} = 40'h08_09_07_02_05;
    show("after a queue");
    {>>{q[1:2], a with [0 +: q[2]]}} = 32'h07_02_08_09;
    show("read in a range");
    {>>{words[1:2], n}} = 32'h41_42_43_05;
    $display("strings: %p n %0d", words, n);
  end
endmodule
