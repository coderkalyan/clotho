// 11.4.14.4, 7.10, 7.5: a range that asks for the size of a queue or dynamic array which a range before it has resized gets
// the new size, also by `$` and through a `ref` argument.
module top;
  byte q [$], bounded [$:3], d [], a [$];
  function automatic void show(string name);
    $display("%s: %p", name, a);
    a = {};
  endfunction
  function automatic void append(ref byte r [$]);
    {>>{r with [$+1 +: 2], a with [0 +: q.size()]}} = 48'h01_02_A1_A2_A3_A4;
  endfunction
  initial begin
    q = '{9, 9};
    {>>{q with [$+1 +: 1], q with [$+1 +: 2]}} = 24'h01_02_03;
    $display("two appends: %p", q);
    {>>{q with [0 +: 1], a with [0 +: $size(q)]}} = 48'h01_A1_A2_A3_A4_A5;
    show("inside");
    q = '{9, 9};
    append(q);
    show("by reference");
    bounded = '{9};
    {>>{bounded with [1 +: 3], a with [0 +: bounded.size()]}} = 56'h01_02_03_A1_A2_A3_A4;
    show("bounded");
    d = new[1];
    {>>{d with [2 +: 1], a with [0 +: d.size()]}} = 32'h01_A1_A2_A3;
    show("dynamic array");
    {>>{q[0:1], a with [0 +: q.size()]}} = 48'h01_02_A1_A2_A3_A4;
    show("slice");
  end
endmodule
