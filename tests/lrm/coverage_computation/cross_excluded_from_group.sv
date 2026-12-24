// 19.11.2: a cross without bins does not lower its covergroup's coverage.
module t;
  int va, vb;
  covergroup cg;
    a: coverpoint va { bins x = {0}; }
    b: coverpoint vb { bins y = {0}; }
    ab: cross a, b { ignore_bins ig = binsof(a); }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    $display("%0.2f", g.get_inst_coverage());
  end
endmodule
