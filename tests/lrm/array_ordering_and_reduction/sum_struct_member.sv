// 7.12.3: with a with clause a reduction combines the values of the expression, so the
// elements can be unpacked structures (ruling R6).
module top;
  typedef struct {
    string name;
    int a;
  } rec_t;
  rec_t q[$] = '{'{"x", 1}, '{"y", 5}, '{"z", 3}};
  int y;
  initial begin
    y = q.sum(r) with (r.a);
    $display("y=%0d", y);
  end
endmodule
