// 12.5: an item after the matching one is not evaluated. Every item has a single
// expression, so nothing here depends on how a list is evaluated.
module top;
  int v = 5;

  function automatic int item(int id, int value);
    $display("eval %0d", id);
    return value;
  endfunction

  initial begin
    case (v)
      item(1, 4): $display("took 1");
      item(2, 5): $display("took 2");
      item(3, 5): $display("took 3");
    endcase
  end
endmodule
