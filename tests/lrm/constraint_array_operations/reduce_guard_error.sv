// In a guard, FALSE && ERROR is FALSE and TRUE || ERROR is TRUE. An evaluation error in a
// reduction beside such an operand is therefore no error (18.5.12).
module t;
  class C;
    rand bit [3:0] v, w;
    bit off = 0, on = 1;
    logic [3:0] s[2] = '{4'bxxxx, 4'd1};
    constraint conjunction { (off && s.sum() == 5) -> v == 3; }
    constraint disjunction { (on || s.sum() == 5) -> w == 3; }
  endclass

  C c;
  int ret;
  bit failed, other;

  initial begin
    c = new;
    repeat (200) begin
      ret = c.randomize();
      if (ret != 1 || c.w != 3) failed = 1;
      if (c.v != 3) other = 1;
    end
    $display("failed: %0d, v other than 3: %0d", failed, other);
  end
endmodule
