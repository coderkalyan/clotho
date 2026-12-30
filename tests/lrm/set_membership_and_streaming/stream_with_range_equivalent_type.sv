// 11.4.14.4, 13.5.2, 6.22.2, 25.9: a range reads what was unpacked before it also under a name of an equivalent type: a
// `ref` formal can be a vector for a packed structure, or have another range than its actual, and a virtual interface
// refers to a structure that is declared in the interface.
interface I;
  struct { byte n; } s;
  struct packed { byte hi, lo; } p;
endinterface
module port_name (ref byte r [3:0]);
  byte a [$];
  initial begin
    #2 {>>{r with [3:2], a with [0 +: top.shared[1]]}} = 32'h01_02_A3_A4;
    $display("port: %h %h", a[0], a[1]);
    {>>{top.shared with [1:2], a with [0 +: r[1]]}} = 32'h01_02_A5_A6;
    $display("actual of the port: %h %h", a[0], a[1]);
  end
endmodule
module top;
  typedef struct packed { bit [7:0] tag, len; } header_t;
  typedef bit [15:0] vector_t;
  byte shared [0:3];
  port_name port (shared);
  I first ();
  I second ();
  virtual I v = second;
  header_t header, headers [2];
  byte a [0:2], up [1:2], down [2:1], values [0:3];
  function automatic void show(string name);
    $display("%s: %h %h %h", name, a[0], a[1], a[2]);
    a = '{default: 0};
  endfunction
  task automatic packed_name(ref vector_t r);
    {>>{header, a with [0 +: r[7:0]]}} = 32'h07_02_11_12;
    show("structure through a vector");
    {>>{r, a with [0 +: header.len]}} = 32'h07_01_21_22;
    show("vector through a structure");
  endtask
  task automatic element_name(ref vector_t r);
    {>>{headers[1], a with [0 +: r[7:0]]}} = 32'h07_02_31_32;
    show("element through a vector");
  endtask
  task automatic array_name(ref byte r [0:1]);
    {>>{up[1], a with [0 +: r[0]]}} = 24'h02_41_42;
    show("array through another range");
    {>>{r[1], a with [0 +: up[2]]}} = 24'h02_51_52;
    show("other range through the array");
    {>>{r, a with [0 +: up[2]]}} = 32'h01_02_61_62;
    show("whole array");
  endtask
  task automatic descending_name(ref byte r [0:1]);
    {>>{down[2], a with [0 +: r[0]]}} = 24'h02_71_72;
    show("descending array");
    r[0] = 0;
    {>>{down[1], a with [0 +: r[0]]}} = 24'h02_81_82;
    show("other element");
  endtask
  // The element after an index is another one in each of the two ranges.
  task automatic array_range(ref byte r [3:0], ref byte s [1:4]);
    values = '{default: 0};
    {>>{r with [3:2], a with [0 +: values[1]]}} = 32'h01_02_91_92;
    show("range of a descending name");
    {>>{r[3:2], a with [0 +: s[2]]}} = 32'h01_02_93_94;
    show("slice, two names");
    {>>{values with [1:2], a with [0 +: r[1]]}} = 32'h01_02_95_96;
    show("range of the array");
    values = '{default: 0};
    {>>{s with [2:3], a with [0 +: values[3]]}} = 32'h01_02_97_98;
    show("element beside the range");
  endtask
  initial begin
    {>>{v.s.n, a with [0 +: second.s.n]}} = 24'h02_A1_A2;
    show("structure in an interface");
    {>>{second.s, a with [0 +: v.s.n]}} = 24'h02_B1_B2;
    show("virtual interface");
    {>>{v.p.lo, a with [0 +: second.p[7:0]]}} <= 24'h02_C1_C2;
    #1 show("packed structure");
    {>>{v.s.n, a with [0 +: first.s.n]}} = 24'h02_D1_D2;
    show("other instance");
    packed_name(header);
    element_name(headers[1]);
    array_name(up);
    descending_name(down);
    array_range(values, values);
  end
endmodule
