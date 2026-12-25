// 19.6, 19.11: the coverpoints a cross declares for its variables count in the covergroup.
module t;
  bit a, b;
  covergroup cg;
    ab: cross a, b;
  endgroup
  cg g = new;
  initial begin
    g.sample();
    $display("ab %0.2f", g.ab.get_inst_coverage());
    $display("g %0.2f", g.get_inst_coverage());
  end
endmodule
