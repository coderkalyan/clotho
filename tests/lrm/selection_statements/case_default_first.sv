// 12.5: the search ignores the default item, wherever it is written.
module top;
  task check(int v);
    case (v)
      default: $display("%0d: default", v);
      1:       $display("%0d: one", v);
      2:       $display("%0d: two", v);
    endcase
  endtask

  initial begin
    check(2);
    check(7);
  end
endmodule
