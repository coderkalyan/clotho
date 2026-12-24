// 11.2.2, 6.22.2(e): queues are equivalent only if their element types are; int is
// 2-state and integer 4-state.
module top;
  int q[$] = {1, 2};
  integer p[$] = {1, 2};

  initial begin
    if (q == p) $display("equal");
    $display("done");
  end
endmodule
