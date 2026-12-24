// 19.7: at_least assigned after a hit is compared with the hits so far, raised or lowered.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x { bins z = {0}; }
  endgroup
  cg g;
  initial begin
    g = new;
    x = 0;
    g.sample();
    $display("1 hit, at_least 1: %0.2f", g.a.get_inst_coverage());
    g.a.option.at_least = 2;
    $display("1 hit, at_least 2: %0.2f", g.a.get_inst_coverage());
    g.sample();
    $display("2 hits, at_least 2: %0.2f", g.a.get_inst_coverage());
    g.a.option.at_least = 3;
    $display("2 hits, at_least 3: %0.2f", g.a.get_inst_coverage());
    g.a.option.at_least = 2;
    $display("2 hits, at_least 2 again: %0.2f", g.a.get_inst_coverage());
  end
endmodule
