// An omitted argument takes its default, evaluated by the new that omits it.
module top;
  int dflt;
  covergroup cg (int want = dflt);
    is1: coverpoint want { bins b = {1}; }
    is2: coverpoint want { bins b = {2}; }
  endgroup
  cg a, b, c;
  initial begin
    dflt = 1;
    a = new;
    b = new(2);
    dflt = 2;
    c = new;
    a.sample();
    b.sample();
    c.sample();
    $display("default 1: 1=%0.0f 2=%0.0f", a.is1.get_inst_coverage(), a.is2.get_inst_coverage());
    $display("given 2:   1=%0.0f 2=%0.0f", b.is1.get_inst_coverage(), b.is2.get_inst_coverage());
    $display("default 2: 1=%0.0f 2=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage());
  end
endmodule
