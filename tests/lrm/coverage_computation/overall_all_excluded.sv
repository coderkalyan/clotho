// 19.11: when no covergroup has anything to cover, $get_coverage is 100.0, as without
// covergroups, although such a covergroup's own coverage is 0.0.
module t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b = {[1:0]}; }
  endgroup
  cg g = new;
  initial begin
    $display("covergroup %0.2f", cg::get_coverage());
    $display("overall %0.2f", $get_coverage());
  end
endmodule
