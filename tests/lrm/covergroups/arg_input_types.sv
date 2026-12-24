// An input argument of any type keeps the whole value passed to new.
module top;
  typedef struct { int m; int n; } st_t;
  string s;
  real r;
  bit [199:0] w;
  st_t st;
  int arr [3];
  covergroup cg (input string fs, real fr, bit [199:0] fw, st_t fst, int farr [3]);
    cs: coverpoint (fs == "ab") { bins old = {1}; }
    cr: coverpoint (fr == 2.5) { bins old = {1}; }
    cw: coverpoint fw[199:192] { bins old = {8'h5a}; }
    cst: coverpoint fst.m { bins old = {3}; }
    carr: coverpoint farr[2] { bins old = {4}; }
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
