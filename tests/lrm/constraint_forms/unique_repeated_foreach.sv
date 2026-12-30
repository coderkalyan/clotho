// In the iteration in which the loop variable selects an element that is also listed by a
// constant index, the group has one member and no effect. 18.5.4 does not mention repetition, so
// this is a ruling on its "group of variables".
module t;
  class C;
    rand bit [1:0] a[3];
    constraint u { foreach (a[i]) unique {a[0], a[i]}; }
  endclass

  C c;
  bit failed, first_equal, others_equal;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] == c.a[1] || c.a[0] == c.a[2]) first_equal = 1;
      if (c.a[1] == c.a[2]) others_equal = 1;
    end
    $display("failed: %0d", failed);
    $display("a[0] can equal another: %0d", first_equal);
    $display("a[1] can equal a[2]: %0d", others_equal);
  end
endmodule
