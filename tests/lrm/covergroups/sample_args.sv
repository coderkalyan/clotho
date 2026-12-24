// A customized sample() samples its actual arguments, or their defaults.
module top;
  covergroup cg with function sample(int v, int w = 7);
    v1: coverpoint v { bins b = {1}; }
    v2: coverpoint v { bins b = {2}; }
    w5: coverpoint w { bins b = {5}; }
    w7: coverpoint w { bins b = {7}; }
  endgroup
  cg a = new;
  cg b = new;
  initial begin
    a.sample(1);
    b.sample(2, 5);
    $display("a: v1=%0.0f v2=%0.0f w5=%0.0f w7=%0.0f", a.v1.get_inst_coverage(),
             a.v2.get_inst_coverage(), a.w5.get_inst_coverage(), a.w7.get_inst_coverage());
    $display("b: v1=%0.0f v2=%0.0f w5=%0.0f w7=%0.0f", b.v1.get_inst_coverage(),
             b.v2.get_inst_coverage(), b.w5.get_inst_coverage(), b.w7.get_inst_coverage());
  end
endmodule
