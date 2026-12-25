// 7.5, 7.4.4: dimensions given in stages; those of the variable come to the left of
// those of its type.
module test;
  typedef int da_t[];
  typedef int pair_t[2];
  da_t a[3];
  pair_t b[];
  da_t c;
  initial begin
    a[2] = new[4];
    $display("%0d %0d", a[0].size(), a[2].size());
    b = new[5];
    b[4][1] = 3;
    $display("%0d %0d", b.size(), b[4][1]);
    c = new[6];
    $display("%0d", c.size());
  end
endmodule
