// An operand of `unique` in a foreach can differ between iterations while its arrays do not:
// each iteration's variable differs from every element (18.5.4).
module t;
  class C;
    rand bit [1:0] b[3];
    bit [1:0] s[2] = '{1, 2};
    constraint c { foreach (b[i]) unique { b[i], s }; }
  endclass

  C c = new;
  bit failed, wrong;
  bit [3:0] seen;

  initial begin
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      foreach (c.b[i]) begin
        if (c.b[i] == 1 || c.b[i] == 2) wrong = 1;
        seen[c.b[i]] = 1;
      end
    end
    $display("failed: %0d, wrong: %0d, seen: %b", failed, wrong, seen);
  end
endmodule
