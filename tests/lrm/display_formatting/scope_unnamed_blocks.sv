// A block with declarations is a scope, but without a name: %m prints the
// enclosing name. A loop that declares its variable creates such a block.
module top;
  int a [1];
  initial begin : blk
    begin
      int i;
      i = 1;
      $display("variable %m");
    end
    for (int k = 0; k < 1; k++) $display("for %m");
    foreach (a[j]) $display("foreach %m");
  end
endmodule
