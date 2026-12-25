// 19.11, 19.7.1 (Table 19-3): $get_coverage is 100.0 when all covergroups have weight 0,
// whatever is covered. The weight of a covergroup there is type_option.weight.
module t;
  int v;
  covergroup cg;
    type_option.weight = 0;
    cp: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    $display("%0.2f", $get_coverage());
  end
endmodule
