// 7.4.5, 7.8.6, 7.10.5: a write with an invalid index performs no operation, and a read with one gives the default value.
// So a range that reads such an element of an operand before it does not get the bits that the element took.
module top;
  byte a [0:2], h [0:3], q [$] = '{0, 0}, d [], bounded [$:2], entries [logic [3:0]], names [string];
  struct { byte n, m; } s [2];
  logic [3:0] key = 'x;
  int i;
  function automatic void show(string name);
    $display("%s: %h %h", name, a[0], a[1]);
    a = '{default: 0};
  endfunction
  initial begin
    i = 4;
    {>>{h[i], a with [0 +: h[i]]}} = 24'h02_11_12;
    show("past the end");
    i = -1;
    {>>{h[i], a with [0 +: h[i]]}} <= 24'h02_21_22;
    #1 show("below 0");
    i = 3;
    {>>{h[i], a with [0 +: h[i]]}} = 24'h02_31_32;
    show("last");
    i = 2;
    {>>{s[i].n, a with [0 +: s[i].n]}} = 24'h02_41_42;
    show("member of no element");
    d = new[2];
    {>>{d[i], a with [0 +: d[i]]}} = 24'h02_51_52;
    show("dynamic array");
    i = 5;
    {>>{q[i], a with [0 +: q[i]]}} = 24'h02_61_62;
    show("queue");
    {>>{q with [0 +: 6], q[1], a with [0 +: q[1]]}} = 72'h00_00_00_00_00_00_02_71_72;
    show("queue after a range of it");
    {>>{entries[key], a with [0 +: entries[key]]}} = 24'h02_81_82;
    show("unknown key");
    key = 3;
    {>>{entries[key], a with [0 +: entries[key]]}} = 24'h02_91_92;
    show("known key");
    {>>{names["n"], a with [0 +: names["n"]]}} = 24'h02_A1_A2;
    show("string key");
    {>>{names["n"], a with [0 +: names["m"]]}} = 24'h02_B1_B2;
    show("other string key");
    {>>{bounded with [0 +: 5], a with [0 +: bounded[4]]}} = 56'h00_00_00_00_02_C1_C2;
    show("dropped by the bound");
  end
endmodule
