// Slices that overlap give one group of the elements that either contains, so a[0] differs
// from a[2] although no slice has both. The shared element is one member. 18.5.4 does not
// mention repetition, so this is a ruling on its "group of variables".
module t;
  class C;
    rand bit [1:0] a[3];
    constraint u { unique {a[0:1], a[1:2]}; }
  endclass

  C c;
  bit failed, neighbors_equal, ends_equal;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] == c.a[1] || c.a[1] == c.a[2]) neighbors_equal = 1;
      if (c.a[0] == c.a[2]) ends_equal = 1;
    end
    $display("failed: %0d", failed);
    $display("neighbors can be equal: %0d", neighbors_equal);
    $display("a[0] can equal a[2]: %0d", ends_equal);
  end
endmodule
