// Copying an array or a structure copies the strings in it, and comparing
// aggregates compares the contents of the strings.
module t;
  typedef struct {
    int n;
    string s;
  } rec_t;
  string a[2], b[2];
  rec_t r, q;
  initial begin
    a = '{"0123456789012345678901234567890123456789", "de"};
    b = a;
    $display("array equal %b", a == b);
    a[0][0] = "X";
    $display("array source [%s]", a[0]);
    $display("array copy [%s]", b[0]);
    $display("array equal %b", a == b);
    r = '{1, "0123456789012345678901234567890123456789"};
    q = r;
    $display("struct equal %b", r == q);
    r.s[0] = "X";
    $display("struct source [%s]", r.s);
    $display("struct copy [%s]", q.s);
    $display("struct equal %b", r == q);
  end
endmodule
