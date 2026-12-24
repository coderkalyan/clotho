// 19.7: a covergroup's option.weight is the weight of that instance, here in the type
// coverage, which is the weighted average of the instances (19.11.3).
module t;
  bit x;
  covergroup cg;
    a: coverpoint x { bins z = {0}; }
  endgroup
  cg g1, g2;
  initial begin
    g1 = new;
    g2 = new;
    x = 0;
    g1.sample();
    $display("equal weights %0.2f", cg::get_coverage());
    g1.option.weight = 3;
    $display("weights 3 and 1 %0.2f", cg::get_coverage());
  end
endmodule
