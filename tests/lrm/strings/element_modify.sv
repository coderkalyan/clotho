// A string inside an array, a structure or an object is modified in place, by
// index, by method and by concatenation.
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
  box b;
  initial begin
    a[0] = "abc";
    a[1] = "def";
    a[1][0] = "X";
    $display("array index [%s] [%s]", a[0], a[1]);
    a[1].putc(2, "Z");
    $display("array putc [%s] [%s]", a[0], a[1]);
    a[1] = {a[1], "-", a[0]};
    $display("array concat [%s] [%s]", a[0], a[1]);
    a[1].itoa(77);
    $display("array itoa [%s] [%s]", a[0], a[1]);
    $display("array read %c", a[0][2]);
    r.s = "ghi";
    r.s[1] = "Y";
    $display("struct index [%s]", r.s);
    r.s.putc(2, "Z");
    $display("struct putc [%s]", r.s);
    r.s.itoa(77);
    $display("struct itoa [%s]", r.s);
    b = new;
    b.s = "jkl";
    b.s[1] = "Y";
    $display("class index [%s]", b.s);
    b.s.putc(2, "Z");
    $display("class putc [%s]", b.s);
    b.s.itoa(77);
    $display("class itoa [%s]", b.s);
  end
endmodule
