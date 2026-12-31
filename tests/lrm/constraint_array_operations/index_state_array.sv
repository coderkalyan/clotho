// A random index takes exactly the values whose element meets the constraint. Values outside
// the array are excluded, although reading there would give 0 (7.4.5), which differs from 5.
// That a random index is allowed, and that it is limited to the array, are rulings: 18.4 lists
// only loop variables, constants and state variables.
module t;
  class C;
    rand bit [3:0] equal, differs;
    bit [3:0] a[5] = '{5, 1, 5, 2, 5};
    constraint c { a[equal] == 5; a[differs] != 5; }
  endclass

  C c;
  bit failed;
  bit seen_equal[16], seen_differs[16];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen_equal[c.equal] = 1;
      seen_differs[c.differs] = 1;
    end
    $display("failed: %0d", failed);
    $write("element is 5:");
    foreach (seen_equal[i]) if (seen_equal[i]) $write(" %0d", i);
    $write("\nelement is not 5:");
    foreach (seen_differs[i]) if (seen_differs[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
