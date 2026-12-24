// Arguments of new can be bound by name.
module top;
  covergroup cg (int lo, int hi);
    lo1: coverpoint lo { bins b = {1}; }
    hi2: coverpoint hi { bins b = {2}; }
  endgroup
  cg c = new(.hi(2), .lo(1));
  initial begin
    c.sample();
    $display("lo1=%0.0f hi2=%0.0f", c.lo1.get_inst_coverage(), c.hi2.get_inst_coverage());
  end
endmodule
