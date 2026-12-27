// An inactive variable keeps its value, which restricts the active ones and can make the
// call fail (18.8).
module t;
  class C;
    rand bit [2:0] a, b;
    constraint c { a < b; }
  endclass

  C c;
  bit seen[8];
  bit failed;
  int ret;

  initial begin
    c = new;
    c.b.rand_mode(0);
    c.b = 2;
    repeat (1000) begin
      if (c.randomize() != 1 || c.b != 2) failed = 1;
      seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
    c.b = 0;
    ret = c.randomize();
    $display("b=0 returned %0d: b=%0d", ret, c.b);
  end
endmodule
