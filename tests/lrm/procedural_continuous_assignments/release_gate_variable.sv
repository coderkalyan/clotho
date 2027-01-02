// 10.6.2, 10.3.2: by a ruling on 10.6.2, a released variable that a gate drives returns to
// the present output of the gate in the same time step, without waiting for the gate's
// next change or for its delay.
module top;
  logic a = 1'b0;
  logic b = 1'b0;
  logic v;
  logic s;

  buf g1 (v, a);
  buf #5 g2 (s, b);

  initial begin
    #10 force v = 1'b1;
    #1 $display("forced: %b", v);
    release v;
    #1 $display("released, input unchanged: %b", v);
    force v = 1'bz;
    #1 a = 1'b1;
    #1 $display("input changed while forced: %b", v);
    release v;
    #1 $display("released: %b", v);
    a = 1'b0;
    #1 $display("driven after the release: %b", v);

    force s = 1'bz;
    #1 b = 1'b1;
    #2 release s;
    #1 $display("released before the gate's delay ends: %b", s);
    #5 $display("after the delay: %b", s);
    force s = 1'bz;
    #1 release s;
    #1 $display("released, delayed gate settled: %b", s);
  end
endmodule
