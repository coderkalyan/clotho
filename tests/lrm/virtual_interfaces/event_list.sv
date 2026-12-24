// Lists of event expressions over members of one or two handles, in event
// controls executed by forked processes.
interface bus;
  logic a = 0, b = 0, c = 0, en = 0;
endinterface

module top;
  bus i0();
  bus i1();
  virtual bus w = i0;
  virtual bus v = i1;
  string t[5];

  initial
    fork
      forever @(v.a & v.b or v.c) t[0] = {t[0], $sformatf(" %0d", $time)};
      forever @(v.c or v.a & v.b) t[1] = {t[1], $sformatf(" %0d", $time)};
      forever @(posedge (v.a & v.b) iff v.en or negedge v.c) t[2] = {t[2], $sformatf(" %0d", $time)};
      forever @(w.a & v.a) t[3] = {t[3], $sformatf(" %0d", $time)};
      forever @(w.a & v.a or w.b) t[4] = {t[4], $sformatf(" %0d", $time)};
    join

  initial begin
    #1 i1.a = 1;
    #1 i1.b = 1;
    #1 i1.c = 1;
    #1 i1.a = 0;
    #1 i1.en = 1;
    #1 i1.a = 1;
    #1 i1.c = 0;
    #3 i0.a = 1;
    #1 i1.a = 0;
    #1 i0.b = 1;
    #1 i0.c = 1;
    #1;
    $display("expression or member%s", t[0]);
    $display("member or expression%s", t[1]);
    $display("edges and iff%s", t[2]);
    $display("two handles%s", t[3]);
    $display("two handles or member%s", t[4]);
  end
endmodule
