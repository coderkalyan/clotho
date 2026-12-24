// A ref argument of any type follows the actual after new.
module top;
  typedef struct { int m; int n; } st_t;
  string s;
  real r;
  bit [199:0] w;
  st_t st;
  int arr [3];
  covergroup cg (ref string fs, ref real fr, ref bit [199:0] fw, ref st_t fst, ref int farr [3]);
    cs: coverpoint (fs == "cd") { bins now = {1}; }
    cr: coverpoint (fr == 3.5) { bins now = {1}; }
    cw: coverpoint fw[199:192] { bins now = {8'ha5}; }
    cst: coverpoint fst.m { bins now = {5}; }
    carr: coverpoint farr[2] { bins now = {6}; }
  endgroup
  cg c;
  initial begin
    s = "ab";
    r = 2.5;
    w = {8'h5a, 192'b0};
    st = '{3, 0};
    arr = '{0, 0, 4};
    c = new(s, r, w, st, arr);
    s = "cd";
    r = 3.5;
    w = {8'ha5, 192'b0};
    st = '{5, 0};
    arr = '{0, 0, 6};
    c.sample();
    $display("string: %0.0f", c.cs.get_inst_coverage());
    $display("real:   %0.0f", c.cr.get_inst_coverage());
    $display("wide:   %0.0f", c.cw.get_inst_coverage());
    $display("struct: %0.0f", c.cst.get_inst_coverage());
    $display("array:  %0.0f", c.carr.get_inst_coverage());
  end
endmodule
