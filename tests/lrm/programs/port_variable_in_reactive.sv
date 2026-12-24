// 24.3.2: design variables connected to program output ports are updated in the
// reactive region set. The program sees the new values after #0, and the design
// process that one wakes runs later, in the Active region.
module top;
  logic v;
  real r;
  logic [99:0] w;
  p p_i(v, r, w);
  always @(v) if ($time > 0) $display("design v=%b", v);
endmodule

program p(output logic ov, output real o_r, output logic [99:0] ow);
  initial begin
    #5 ov = 1;
    o_r = 2.5;
    ow = {4'ha, 96'h5};
    #0 $display("program v=%b", top.v);
    $display("program r=%0.1f", top.r);
    $display("program w=%h", top.w);
    #5;
  end
endprogram
