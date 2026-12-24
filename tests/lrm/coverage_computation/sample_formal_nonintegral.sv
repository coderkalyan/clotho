// 19.8.1: sample() formals need not be integral; a real, a string and an unpacked array
// can be used in coverpoint and guard expressions.
module t;
  covergroup cg with function sample (real r, string s, int a[4]);
    rp: coverpoint int'(r * 4.0) { bins b = {5}; }
    sp: coverpoint a[0] iff (s == "on") { bins b = {6}; }
    ap: coverpoint a[2] { bins b = {9}; }
  endgroup
  cg g = new;
  int arr[4] = '{6, 7, 9, 8};
  initial begin
    g.sample(1.25, "off", arr);
    $display("real %0.2f", g.rp.get_inst_coverage());
    $display("unpacked array %0.2f", g.ap.get_inst_coverage());
    $display("string off %0.2f", g.sp.get_inst_coverage());
    g.sample(1.25, "on", arr);
    $display("string on %0.2f", g.sp.get_inst_coverage());
  end
endmodule
