// Strings inside arrays, structures and objects also start as "".
module t;
  typedef struct {
    int n;
    string s;
  } rec_t;
  class box;
    string s;
  endclass
  string a[2];
  rec_t r;
  string d[];
  box b;
  initial begin
    d = new[2];
    b = new;
    $display("array [%s] %0d", a[1], a[1].len());
    $display("struct [%s] %0d", r.s, r.s.len());
    $display("dynamic [%s] %0d", d[1], d[1].len());
    $display("class [%s] %0d", b.s, b.s.len());
  end
endmodule
