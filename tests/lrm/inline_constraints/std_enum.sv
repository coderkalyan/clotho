// An enum argument of std::randomize() takes the named values of its type only (18.3,
// 18.12).
module t;
  typedef enum bit [2:0] {A = 1, B = 4, C = 6} letter_t;

  letter_t e;
  int ret;
  bit seen[8];
  bit ok;

  initial begin
    ok = 1;
    repeat (1000) begin
      ret = std::randomize(e) with { e != B; };
      if (ret != 1) ok = 0;
      seen[e] = 1;
    end
    $write("returned 1: %0d, e:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
