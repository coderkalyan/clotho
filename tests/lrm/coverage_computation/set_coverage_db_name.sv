// 19.9: $set_coverage_db_name names the file written at the end of the run; the call
// itself leaves the collected coverage alone.
module t;
  int v;
  covergroup cg;
    cp: coverpoint v { bins b[] = {[0:1]}; }
  endgroup
  cg g = new;
  initial begin
    g.sample();
    $set_coverage_db_name("set_coverage_db_name.db");
    $display("%0.2f", cg::get_coverage());
  end
endmodule
