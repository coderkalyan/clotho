// 7.4.5, Table 7-1: in a nonexistent structure element, a member with an initial
// assignment in its declaration reads as that value.
module test;
  typedef struct {
    int a = 7;
    int b;
  } rec_t;
  rec_t d[];
  rec_t r;
  int i;
  initial begin
    d = new[1];
    r.a = 1;
    r.b = 2;
    d[0] = r;
    i = 1;
    r = d[i];
    $display("%0d %0d", r.a, r.b);
  end
endmodule
