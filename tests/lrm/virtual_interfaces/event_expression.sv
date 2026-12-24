// Event expressions over members reached through a handle: the value of the
// expression has to change, an edge is of its LSB, and iff only qualifies.
interface bus;
  logic a = 0, b = 0, c = 0, en = 0;
  int i = 0;
  logic [3:0] d = 0;
endinterface

module top;
  bus i0();
  bus i1();
  virtual bus v = i1;
  string s_and, s_sel, s_lsb, s_iff, s_pos, s_neg, s_edge;

  initial forever @(v.a & v.b) s_and = {s_and, $sformatf(" %0d", $time)};
  initial forever @(v.d[v.i]) s_sel = {s_sel, $sformatf(" %0d", $time)};
  initial forever @(posedge v.d) s_lsb = {s_lsb, $sformatf(" %0d", $time)};
  initial forever @(v.d iff v.en) s_iff = {s_iff, $sformatf(" %0d", $time)};
  initial forever @(posedge v.c) s_pos = {s_pos, $sformatf(" %0d", $time)};
  initial forever @(negedge v.c) s_neg = {s_neg, $sformatf(" %0d", $time)};
  initial forever @(edge v.c) s_edge = {s_edge, $sformatf(" %0d", $time)};

  initial begin
    #1 i1.a = 1;
    #1 i1.b = 1;
    #1 i1.d = 4'b0100;
    #1 i1.i = 2;
    #1 i1.en = 1;
    #1 i1.d = 4'b0101;
    #1 i1.d = 4'b0001;
    #1 i1.a = 0;
  end

  initial begin
    #1 i1.c = 1;
    #1 i1.c = 0;
    #1 i1.c = 1'bx;
    #1 i1.c = 1'bz;
    #1 i1.c = 1;
    #1 i1.c = 1'bx;
    #1 i1.c = 0;
    #1 i1.c = 1'bz;
    #1 i1.c = 0;
  end

  initial begin
    #10;
    i0.a = 1;
    i0.b = 1;
    i0.c = 1;
    i0.en = 1;
    i0.i = 1;
    i0.d = 4'b1111;
    #1;
    $display("operands%s", s_and);
    $display("select%s", s_sel);
    $display("lsb%s", s_lsb);
    $display("iff%s", s_iff);
    $display("posedge%s", s_pos);
    $display("negedge%s", s_neg);
    $display("edge%s", s_edge);
  end
endmodule
