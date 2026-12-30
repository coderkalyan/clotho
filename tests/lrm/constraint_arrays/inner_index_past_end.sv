// Each dimension has its own range: a[0][3] is past the end of row 0 and is not
// the element a[1][0] that may be stored after it. If the bad read returned 0 or
// that element, the calls would succeed.
module top;
  class C;
    rand bit [1:0] a[2][3];
    int j = 3;
    constraint c { a[0][j] != 2; }
  endclass

  C c;
  int successes, changes;

  initial begin
    c = new;
    foreach (c.a[i, j]) c.a[i][j] = 1;
    repeat (20) begin
      if (c.randomize() != 0) successes++;
      foreach (c.a[i, j]) if (c.a[i][j] != 1) changes++;
    end
    $display("successes=%0d changes=%0d", successes, changes);
  end
endmodule
