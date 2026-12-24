// Edges of one bit of a member, over every transition of Table 9-2. The bit is not
// the LSB, whose edges posedge v.d would give.
interface bus;
  logic [3:0] d = 4'b0000;
endinterface

module top;
  bus i0();
  bus i1();
  virtual bus v = i1;
  string p, n, e;

  initial forever @(posedge v.d[1]) p = {p, $sformatf(" %0d", $time)};
  initial forever @(negedge v.d[1]) n = {n, $sformatf(" %0d", $time)};
  initial forever @(edge v.d[1]) e = {e, $sformatf(" %0d", $time)};

  initial begin
    #1 i1.d = 4'b0010;
    #1 i1.d = 4'b0000;
    #1 i1.d = 4'b00x0;
    #1 i1.d = 4'b00z0;
    #1 i1.d = 4'b0010;
    #1 i1.d = 4'b00x0;
    #1 i1.d = 4'b0000;
    #1 i1.d = 4'b00z0;
    #1 i1.d = 4'b0000;
    #1 i1.d = 4'b00x0;
    #1 i1.d = 4'b0010;
    #1 i1.d = 4'b00z0;
    #1 i1.d = 4'b00x0;
    #1 i1.d = 4'b0000;
    #1 i1.d = 4'b1101;
    #1 i1.d = 4'b0000;
    #1 i0.d = 4'b0010;
    #1 i0.d = 4'b0000;
    #1;
    $display("posedge%s", p);
    $display("negedge%s", n);
    $display("edge%s", e);
  end
endmodule
