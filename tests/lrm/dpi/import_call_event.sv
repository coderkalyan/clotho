// 35.6.2: an output argument changes its actual like an assignment, with a change event.
module t;
  import "DPI-C" function real frexp(input real x, output int e);
  int e;
  real m;
  initial begin
    @(e) $display("e changed to %0d at %0d", e, $time);
  end
  initial begin
    #5 m = frexp(8.0, e);
    #1 $display("m=%0.2f", m);
  end
endmodule
