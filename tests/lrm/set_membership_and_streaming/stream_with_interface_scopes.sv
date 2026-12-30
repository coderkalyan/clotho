// 11.4.14.4, 25.9: a range can refer to data the same operator unpacks before its array, also where
// that variable is in a generate block, a subroutine or a class of an interface and one of its two names
// goes through a virtual interface.
interface I;
  if (1) begin : g byte n; end
  for (genvar k = 0; k < 2; k++) begin : row
    if (1) begin : col byte n; end
  end
  function static void f();
    static byte n;
  endfunction
  class C;
    byte n, m;
  endclass
  C h = new;
  function void own(virtual I other);
    byte a[$];
    g.n = 1;
    {>>{g.n, a with [0 +: other.g.n]}} = 24'h020A0B;
    $display("inside %h %p", g.n, a);
  endfunction
endinterface

module top;
  I i();
  virtual I v = i;
  byte a[$];
  byte b[0:3];

  initial begin
    i.g.n = 1;
    {>>{v.g.n, a with [0 +: i.g.n]}} = 24'h020A0B;
    $display("generate %h %p", i.g.n, a);
    i.g.n = 1;
    a = {};
    {>>{i.g.n, a with [0 +: v.g.n]}} = 24'h020A0B;
    $display("generate reversed %h %p", i.g.n, a);

    i.row[1].col.n = 1;
    a = {};
    {>>{v.row[1].col.n, a with [0 +: i.row[1].col.n]}} = 24'h020A0B;
    $display("nested %h %p", i.row[1].col.n, a);
    i.row[1].col.n = 1;
    a = {};
    {>>{i.row[1].col.n, a with [0 +: v.row[1].col.n]}} = 24'h020A0B;
    $display("nested reversed %h %p", i.row[1].col.n, a);

    i.f.n = 1;
    a = {};
    {>>{v.f.n, a with [0 +: i.f.n]}} = 24'h020A0B;
    $display("function %h %p", i.f.n, a);
    i.f.n = 1;
    a = {};
    {>>{i.f.n, a with [0 +: v.f.n]}} = 24'h020A0B;
    $display("function reversed %h %p", i.f.n, a);

    i.h.n = 1;
    a = {};
    {>>{v.h.n, a with [0 +: i.h.n]}} = 24'h020A0B;
    $display("class %h %p", i.h.n, a);
    i.h.n = 1;
    a = {};
    {<<8{i.h.n, a with [0 +: v.h.n]}} = 24'h0B0A02;
    $display("class reversed %h %p", i.h.n, a);
    // Another property is no part of the stream, so the source may be longer (11.4.14.3).
    i.h.m = 1;
    a = {};
    {<<8{i.h.n, a with [0 +: v.h.m]}} = 24'h0B0A02;
    $display("other property %h %p", i.h.n, a);

    i.g.n = 0;
    {>>{i.g.n, b with [v.g.n]}} = 16'h020A;
    $display("position %h %h %h %h %h", i.g.n, b[0], b[1], b[2], b[3]);
    i.own(i);
  end
endmodule
