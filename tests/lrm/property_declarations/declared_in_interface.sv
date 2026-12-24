// 16.12: a property may be declared in an interface and instantiated by its
// hierarchical name. Each interface instance has its own.
interface bounds;
  logic [3:0] limit;
  property below(x);
    x < limit;
  endproperty
endinterface

module top;
  bit clk;
  logic [3:0] v;
  int t;
  bit [0:3] fail0, fail1;

  bit [0:3][3:0] vs = 16'h3572;

  bounds i0();
  bounds i1();

  a0: assert property (@(posedge clk) i0.below(v)) else fail0[t] = 1;
  a1: assert property (@(posedge clk) i1.below(v)) else fail1[t] = 1;

  initial begin
    i0.limit = 4;
    i1.limit = 6;
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("limit 4: fail %b", fail0);
    $display("limit 6: fail %b", fail1);
  end
endmodule
