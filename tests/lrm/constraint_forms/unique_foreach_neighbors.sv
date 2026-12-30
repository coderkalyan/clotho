// In a foreach, each iteration makes its own unique group of the elements that the loop
// variable selects. A guard on the loop variable excludes the index past the end
// (18.5.4, 18.5.7.1).
module t;
  class C;
    rand bit [1:0] a[3];
    constraint u { foreach (a[i]) if (i < 2) unique {a[i], a[i + 1]}; }
  endclass

  C c;
  bit failed, neighbors_equal, ends_equal;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] == c.a[1] || c.a[1] == c.a[2]) neighbors_equal = 1;
      if (c.a[0] == c.a[2]) ends_equal = 1;
    end
    $display("failed: %0d", failed);
    $display("neighbors can be equal: %0d", neighbors_equal);
    $display("a[0] can equal a[2]: %0d", ends_equal);
  end
endmodule
