// 7.4.5, Table 7-1: a nonexistent structure element reads as a structure whose members
// have the values given for their own types.
module test;
  typedef struct {
    int a;
    logic [3:0] b;
    string s;
  } rec_t;
  rec_t d[];
  rec_t r;
  int i;
  initial begin
    d = new[1];
    r.a = 1;
    r.b = 4'd2;
    r.s = "hi";
    d[0] = r;
    i = 1;
    r = d[i];
    $display("%0d %b [%s]", r.a, r.b, r.s);
    $display("%0d %b [%s]", d[i].a, d[i].b, d[i].s);
  end
endmodule
