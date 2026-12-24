// 19.11.3, 19.11.1: the count of a merged bin is the sum of its counts in the instances,
// and it is covered when that reaches the greatest at_least of the instances, even if it
// is covered in one of them.
module t;
  int v;
  covergroup cg (int m);
    type_option.merge_instances = 1;
    option.at_least = m;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g1 = new(1);
  cg g2 = new(4);
  cg g3 = new(2);
  initial begin
    g1.sample();
    g1.sample();
    g3.sample();
    $display("2 + 0 + 1 hits %0.2f", cg::get_coverage());
    g2.sample();
    $display("2 + 1 + 1 hits %0.2f", cg::get_coverage());
  end
endmodule
