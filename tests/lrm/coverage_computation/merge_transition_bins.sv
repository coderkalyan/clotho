// 19.11.3: transition bins t[] overlap where they have the same transition.
module t;
  int v;
  covergroup cg (int l, int h);
    type_option.merge_instances = 1;
    cp: coverpoint v { bins b[] = ([l:h] => 3); }
  endgroup
  cg g1 = new(0, 1);
  cg g2 = new(1, 2);
  initial begin
    v = 1;
    g1.sample();
    g2.sample();
    v = 3;
    g1.sample();
    g2.sample();
    $display("1=>3 in both %0.2f", cg::get_coverage());
  end
endmodule
