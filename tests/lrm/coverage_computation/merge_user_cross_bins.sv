// 19.11.3: bins are compared by name, so a user-defined cross bin is one bin of the type,
// whatever products it has in each instance: here u, <x[1],y> and <x[0],y>.
module t;
  int va, vb;
  covergroup cg (int k);
    type_option.merge_instances = 1;
    a: coverpoint va { bins x[] = {[0:1]}; }
    b: coverpoint vb { bins y = {0}; }
    ab: cross a, b { bins u = binsof(a) intersect {k}; }
  endgroup
  cg g1 = new(0);
  cg g2 = new(1);
  initial begin
    g1.sample();
    $display("u in g1 %0.2f", cg::ab::get_coverage());
    va = 1;
    g2.sample();
    $display("u in both %0.2f", cg::ab::get_coverage());
  end
endmodule
