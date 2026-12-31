// A with expression can test each element against another array. Exactly two of the three
// elements are in the set (11.4.13, 18.5.7.2).
module t;
  class C;
    rand bit [1:0] a[3];
    bit [1:0] s[2] = '{1, 3};
    constraint c { a.sum() with (int'(item inside {s})) == 2; }
  endclass

  C c;
  bit failed, wrong;
  bit [2:0] seen_out;
  int count;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      count = 0;
      foreach (c.a[i]) if (c.a[i] == 1 || c.a[i] == 3) count++; else seen_out[i] = 1;
      if (count != 2) wrong = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong count: %0d", wrong);
    $display("each element can be the one outside: %b", seen_out);
  end
endmodule
