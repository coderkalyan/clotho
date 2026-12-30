// In a guard, FALSE && ERROR is FALSE, so a state index outside the array beside a false operand
// does not make the call fail (18.5.12). A warning about the index is allowed (7.4.5).
module t;
  class C;
    rand bit [3:0] n;
    bit on;
    bit [3:0] a[2] = '{1, 2};
    int i = 7;
    constraint c { (on && a[i] == 1) -> n == 4; }
  endclass

  C c;
  int ret;
  bit failed, varied;
  bit [3:0] last;

  initial begin
    c = new;
    repeat (200) begin
      ret = c.randomize();
      if (ret != 1) failed = 1;
      if (c.n != last) varied = 1;
      last = c.n;
    end
    $display("failed: %0d, n varies: %0d", failed, varied);
  end
endmodule
