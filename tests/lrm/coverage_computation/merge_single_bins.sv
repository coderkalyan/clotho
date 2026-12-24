// 19.11.3: a bin declared without brackets is one bin of the type, whatever values it has
// in each instance.
module t;
  int v;
  covergroup cg (int l, int h);
    type_option.merge_instances = 1;
    cp: coverpoint v { bins b = {[l:h]}; }
  endgroup
  cg g1 = new(0, 1);
  cg g2 = new(2, 3);
  initial begin
    g1.sample();
    $display("%0.2f", cg::get_coverage());
  end
endmodule
