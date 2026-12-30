// The loop variable of a foreach is an exponent, for each element that a dynamic array has
// after the same call sizes it (18.4, 18.5.7.1).
module t;
  class C;
    rand int d[];
    constraint size { d.size() inside {[1:4]}; }
    constraint p { foreach (d[i]) d[i] == (-2) ** i; }
  endclass

  C c;
  bit seen[5];
  bit failed, wrong;
  int expected;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.d.size() inside {[1:4]}) seen[c.d.size()] = 1;
      else wrong = 1;
      expected = 1;
      for (int i = 0; i < c.d.size(); i++) begin
        if (c.d[i] != expected) wrong = 1;
        expected = expected * -2;
      end
    end
    $display("failed: %0d", failed);
    $display("wrong size or element: %0d", wrong);
    $write("sizes:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
