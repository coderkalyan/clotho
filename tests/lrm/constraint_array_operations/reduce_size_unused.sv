// A size that only a decided operand of a `with` clause uses is not constrained: the array
// keeps it, and its `foreach` constrains the elements it has (18.4; docs/LRM_NOTES.md 272).
module t;
  class C;
    bit [1:0] s[2] = '{1, 2};
    rand bit [3:0] d[];
    rand int n;
    constraint c {
      n == s.sum() with (int'(item == 0 && d.size() > 5));
      foreach (d[k]) d[k] > 12;
    }
  endclass

  C c = new;
  bit failed, wrong;

  initial begin
    c.d = new[2];
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      if (c.n != 0 || c.d.size() != 2) wrong = 1;
      foreach (c.d[k]) if (c.d[k] <= 12) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
