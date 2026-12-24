// A named event of a named block is triggered by hierarchical name.
module m;
  initial begin : b
    event e;
    @e $display("%0d: triggered", $time);
  end
  initial #3 ->b.e;
endmodule
