// 7.10.5, 7.7: passing by value follows the rules of assignment, so a bounded
// formal discards the elements of a longer actual beyond its bound, with a warning.
module top;
  int q[$] = {1, 2, 3};

  function automatic void take(input int f[$:1]);
    $display("formal %0d: %0d %0d", f.size(), f[0], f[1]);
  endfunction

  initial begin
    take(q);
    $display("actual %0d", q.size());
  end
endmodule
