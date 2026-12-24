// 19.11: $get_coverage is 100.0 while there are no covergroup instances; an instance that
// has sampled nothing is not that case.
module t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b = {0}; }
  endgroup
  cg g;
  initial begin
    $display("no instance %0.2f", $get_coverage());
    g = new;
    $display("one instance %0.2f", $get_coverage());
  end
endmodule
