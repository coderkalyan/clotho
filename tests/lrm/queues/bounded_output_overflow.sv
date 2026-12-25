// 7.10.5, 13.5: the value an unbounded output formal passes back is written to the
// bounded actual, which discards the elements beyond its bound, with a warning.
module top;
  int b[$:1];

  function automatic void give(output int f[$]);
    f = {1, 2, 3};
    $display("formal %0d", f.size());
  endfunction

  initial begin
    give(b);
    $display("actual %0d: %0d %0d", b.size(), b[0], b[1]);
  end
endmodule
