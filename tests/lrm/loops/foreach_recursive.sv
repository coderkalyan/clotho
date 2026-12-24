// 12.7.3, 6.21: a foreach keeps its own index and bounds while a recursive call
// runs the same statement over an array of another size.
module t;
  function automatic void visit(int depth);
    int d [];
    d = new[depth + 1];
    foreach (d[i]) begin
      $display("%0d %0d", depth, i);
      if (depth > 0) visit(depth - 1);
    end
  endfunction

  initial
    visit(1);
endmodule
