// A random variable in the with expression is solved for, although the array is state
// (18.5.7.2, 18.3). Two elements exceed t only when t is from 5 to 8.
module t;
  class C;
    rand bit [3:0] t;
    bit [3:0] s[4] = '{3, 9, 5, 12};
    constraint c { s.sum() with (int'(item > t)) == 2; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.t] = 1;
    end
    $display("failed: %0d", failed);
    $write("t:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
