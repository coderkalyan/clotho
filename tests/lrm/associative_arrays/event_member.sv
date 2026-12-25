// 7.8.6, 7.8.7: an event in a nonexistent entry reads as null (Table 7-1), but an
// allocated entry has a new event of its own (6.17).
module top;
  typedef struct {
    int n;
    event ev;
  } st_t;
  st_t s[int];
  initial begin
    $display("missing is null %0d", s[9].ev == null);
    s[1].n = 1;
    s[2].n = 2;
    $display("num %0d", s.num());
    $display("allocated is null %0d %0d", s[1].ev == null, s[2].ev == null);
    $display("shared %0d", s[1].ev == s[2].ev);
  end
endmodule
