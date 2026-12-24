// 19.11.3: without merge_instances, instances weigh by the covergroup's option.weight in
// the covergroup's type coverage, and by the coverpoint's in the coverpoint's.
module t;
  int v;
  covergroup cg (int w, int pw);
    option.weight = w;
    cp: coverpoint v { option.weight = pw; bins b = {0}; }
  endgroup
  cg g1 = new(1, 3);
  cg g2 = new(3, 1);
  initial begin
    g1.sample();
    $display("cg %0.2f", cg::get_coverage());
    $display("cp %0.2f", cg::cp::get_coverage());
  end
endmodule
