// 9.4.2, 23.3.3, 25.9: an event control on a port through a handle follows the net of the
// instance the handle names, also when the module that connects it has several instances.
interface pad(inout wire p);
  int unused;
endinterface

module wrap(input logic d);
  wire w = d;
  pad i(w);
  virtual pad v;
  int rises = 0;

  initial begin
    v = i;
    forever begin
      @(posedge v.p);
      rises++;
    end
  end
endmodule

module top;
  logic a = 0, b = 0;
  wrap x(a), y(b);

  initial begin
    #1 a = 1;
    #1 a = 0;
    #1 a = 1;
    b = 1;
    #1 $display("%0d %0d", x.rises, y.rises);
    $finish(0);
  end
endmodule
