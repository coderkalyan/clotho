// 12.7.2: a repeat keeps its own count while a recursive call runs the same
// statement with another count.
module t;
  function automatic void visit(int depth);
    repeat (depth + 1) begin
      $display("%0d", depth);
      if (depth > 0) visit(depth - 1);
    end
  endfunction

  initial
    visit(1);
endmodule
