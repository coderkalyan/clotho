// 7.10.5, 13.5.1: a formal passed by value is its own variable. An unbounded
// formal does not take the bound of the actual.
module top;
  int b[$:1] = {1, 2};

  function automatic void grow(input int f[$]);
    f.push_back(3);
    $display("formal %0d: %0d %0d %0d", f.size(), f[0], f[1], f[2]);
  endfunction

  initial begin
    grow(b);
    $display("actual %0d: %0d %0d", b.size(), b[0], b[1]);
  end
endmodule
