// A label on a statement that is not a block puts a named block around it.
// A named fork is a level of the hierarchy too.
module m;
  bit t = 1;
  initial begin : b
    l1: $display("%m");
    l2: if (t) $display("%m");
    l3: #1 k: $display("%m");
    fork : f
      $display("%m");
    join
  end
endmodule
