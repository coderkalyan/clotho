// std::randomize() draws from the RNG of the calling process. With the same seed it gives
// the same solutions, whatever objects draw in between (18.13.3, 18.14).
module t;
  class C;
    rand bit [7:0] x, y;
  endclass

  C c;
  process proc;
  bit [7:0] a, b;
  bit [15:0] values[20];
  int ret;
  bit same;

  initial begin
    c = new;
    proc = process::self();
    same = 1;
    for (int pass = 0; pass < 2; pass++) begin
      proc.srandom(1234);
      foreach (values[i]) begin
        if (pass == 1) ret = c.randomize() with { x < y; };
        ret = std::randomize(a, b) with { a < b; };
        if (ret != 1) same = 0;
        if (pass == 0) values[i] = {a, b};
        else if (values[i] != {a, b}) same = 0;
      end
    end
    $display("same sequence: %0d", same);
  end
endmodule
