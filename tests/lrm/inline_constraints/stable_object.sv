// A call with an inline block draws from the RNG of the object. With the same seed it gives
// the same solutions, whatever the thread and other objects draw in between (18.14.3,
// 18.15).
module t;
  class C;
    rand bit [7:0] a, b;
  endclass

  C c, other;
  bit [15:0] values[20];
  bit [15:0] v;
  int unsigned drawn;
  int ret;
  bit same;

  initial begin
    c = new;
    other = new;
    same = 1;
    for (int pass = 0; pass < 2; pass++) begin
      c.srandom(1234);
      foreach (values[i]) begin
        if (pass == 1) begin
          drawn = $urandom;
          ret = std::randomize(v);
          ret = other.randomize() with { a < b; };
        end
        ret = c.randomize() with { a < b; };
        if (ret != 1) same = 0;
        if (pass == 0) values[i] = {c.a, c.b};
        else if (values[i] != {c.a, c.b}) same = 0;
      end
    end
    $display("same sequence: %0d", same);
  end
endmodule
