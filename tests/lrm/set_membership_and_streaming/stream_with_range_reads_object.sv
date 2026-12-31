// 11.4.14.3, 11.4.14.4: a range reads what was unpacked before it into an object, under any name: another handle, a base
// class handle, a `ref` argument, an object inside, or the object taken as bits. A function in the range reads the object
// itself, which is written at the end (ruling on 11.4.14.4).
module top;
  class Inner;
    byte n;
  endclass
  class Base;
    byte len;
    Inner inner;
  endclass
  class Packet extends Base;
    struct { Inner other; byte m; } s;
    byte table_of [int];
  endclass
  Packet p;
  Base   b;
  Inner  i;
  byte   d [$];
  function automatic int old_len();
    return p.len;
  endfunction
  function automatic void show(string name);
    $display("%s: %0d, len %0d n %0d m %0d", name, d.size(), p.len, i.n, p.s.m);
    d = {};
    i.n = 0;
  endfunction
  task automatic by_reference(ref byte r);
    {>>{p, d with [0 +: r]}} = 72'h01_02_03_04_A1_A2_A3_A4_A5;
    show("reference");
    {>>{p, r, d with [0 +: p.table_of[7]]}} = 72'h01_02_03_04_01_B1_B2_B3_B4;
    show("operand by reference");
  endtask
  initial begin
    p = new;
    b = p;
    i = new;
    p.inner = i;
    p.table_of[7] = 0;
    {>>{p, d with [0 +: b.len]}} = 56'h03_02_01_00_C1_C2_C3;
    show("base class handle");
    {>>{b, d with [0 +: p.inner.n]}} = 48'h03_02_01_00_C1_C2;
    show("object inside");
    {>>{p, d with [0 +: i.n]}} = 48'h03_02_01_00_C1_C2;
    show("other handle");
    {>>{p, d with [0 +: byte'(i)]}} = 48'h03_02_01_00_C1_C2;
    show("cast");
    {>>{p, i.n, d with [0 +: p.inner.n]}} = 48'h03_02_01_00_01_C1;
    show("property after the object");
    {>>{i.n, p, d with [0 +: i.n]}} = 56'h01_03_02_01_00_C1_C2;
    show("property before the object");
    {>>{p, d with [0 +: ((i.n++ > 0) ? int'(i.n) : 0)]}} = 56'h03_02_01_00_C1_C2_C3;
    show("written in the range");
    p.len = 1;
    {>>{p, d with [0 +: old_len()]}} = 40'h03_02_01_00_C1;
    show("function");
    by_reference(p.table_of[7]);
  end
endmodule
