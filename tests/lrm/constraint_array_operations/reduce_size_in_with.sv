// A with expression of a reduction uses the size of another array while the call chooses both
// sizes (18.4, 18.5.7.1). The sum is a.size() * b.size() plus the elements of a, so b has at
// most 3 elements. Each call is on a new object, whose arrays are empty.
module t;
  class C;
    rand bit [3:0] a[];
    rand bit [3:0] b[];
    constraint sizes { a.size() inside {[3:4]}; b.size() inside {[1:8]}; }
    constraint total { a.sum() with (int'(item) + b.size()) == 10; }
  endclass

  C c;
  int failed, wrong;
  bit seen[9];

  initial begin
    repeat (200) begin
      c = new;
      if (c.randomize() != 1) begin
        failed++;
      end else begin
        automatic int sum = 0;
        foreach (c.a[i]) sum += c.a[i] + c.b.size();
        if (sum != 10) wrong++;
        seen[c.b.size()] = 1;
      end
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
    $write("sizes of b:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
